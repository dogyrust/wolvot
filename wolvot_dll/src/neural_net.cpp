#include "neural_net.h"
#include "logger.h"

#include <cstdio>
#include <cstring>
#include <cmath>
#include <algorithm>

namespace wolvot {

// ---- LinearLayer ----
void LinearLayer::forward(const float* input, float* output) const {
    // y = W * x + b
    // weight is [out_features x in_features], row-major
    for (int o = 0; o < out_features; ++o) {
        float sum = bias[o];
        const float* row = weight.data() + o * in_features;
        for (int i = 0; i < in_features; ++i) {
            sum += row[i] * input[i];
        }
        output[o] = sum;
    }
}

// ---- LayerNormLayer ----
void LayerNormLayer::forward(float* data) const {
    // Compute mean
    float mean = 0.f;
    for (int i = 0; i < features; ++i)
        mean += data[i];
    mean /= (float)features;

    // Compute variance
    float var = 0.f;
    for (int i = 0; i < features; ++i) {
        float d = data[i] - mean;
        var += d * d;
    }
    var /= (float)features;

    // Normalize, scale, shift
    float inv_std = 1.f / std::sqrt(var + eps);
    for (int i = 0; i < features; ++i) {
        data[i] = (data[i] - mean) * inv_std * gamma[i] + beta[i];
    }
}

// ---- NeuralNet::load ----
bool NeuralNet::load(const std::string& weights_path) {
    FILE* f = fopen(weights_path.c_str(), "rb");
    if (!f) {
        LOG("Failed to open weights file: %s", weights_path.c_str());
        return false;
    }

    auto read_u32 = [&]() -> uint32_t {
        uint32_t v = 0;
        fread(&v, 4, 1, f);
        return v;
    };

    auto read_floats = [&](std::vector<float>& vec, int count) {
        vec.resize(count);
        fread(vec.data(), sizeof(float), count, f);
    };

    // Header
    uint32_t magic = read_u32();
    if (magic != 0x574F4C56) {
        LOG("Bad magic: 0x%08X (expected 0x574F4C56)", magic);
        fclose(f);
        return false;
    }

    uint32_t version    = read_u32();
    uint32_t obs_size   = read_u32();
    uint32_t n_actions  = read_u32();
    uint32_t n_shared   = read_u32();
    uint32_t n_policy   = read_u32();

    LOG("Model: version=%u obs=%u actions=%u shared_layers=%u policy_layers=%u",
        version, obs_size, n_actions, n_shared, n_policy);

    std::vector<uint32_t> shared_sizes(n_shared), policy_sizes(n_policy);
    for (auto& s : shared_sizes) s = read_u32();
    for (auto& s : policy_sizes) s = read_u32();

    // Read layer data
    auto read_block = [&](Block& block) -> bool {
        uint32_t type1 = read_u32();
        if (type1 != 0) { LOG("Expected Linear (0), got %u", type1); return false; }
        block.linear.in_features  = (int)read_u32();
        block.linear.out_features = (int)read_u32();
        read_floats(block.linear.weight, block.linear.out_features * block.linear.in_features);
        read_floats(block.linear.bias, block.linear.out_features);

        uint32_t type2 = read_u32();
        if (type2 != 1) { LOG("Expected LayerNorm (1), got %u", type2); return false; }
        block.norm.features = (int)read_u32();
        read_u32(); // unused out_features
        read_floats(block.norm.gamma, block.norm.features);
        read_floats(block.norm.beta, block.norm.features);

        LOG("  Block: Linear(%d, %d) + LayerNorm(%d)",
            block.linear.in_features, block.linear.out_features, block.norm.features);
        return true;
    };

    // Shared head blocks
    shared_blocks_.resize(n_shared);
    LOG("Loading shared head:");
    for (uint32_t i = 0; i < n_shared; ++i) {
        if (!read_block(shared_blocks_[i])) {
            fclose(f);
            return false;
        }
    }

    // Policy head blocks
    policy_blocks_.resize(n_policy);
    LOG("Loading policy head:");
    for (uint32_t i = 0; i < n_policy; ++i) {
        if (!read_block(policy_blocks_[i])) {
            fclose(f);
            return false;
        }
    }

    // Output layer (final Linear, no LayerNorm after it)
    {
        uint32_t type = read_u32();
        if (type != 0) { LOG("Expected Linear (0) for output, got %u", type); fclose(f); return false; }
        output_layer_.in_features  = (int)read_u32();
        output_layer_.out_features = (int)read_u32();
        read_floats(output_layer_.weight, output_layer_.out_features * output_layer_.in_features);
        read_floats(output_layer_.bias, output_layer_.out_features);
        LOG("Output: Linear(%d, %d)", output_layer_.in_features, output_layer_.out_features);
    }

    // Action lookup table
    n_actions_ = (int)read_u32();
    action_dim_ = (int)read_u32();
    read_floats(action_lut_, n_actions_ * action_dim_);
    LOG("Action LUT: %d x %d", n_actions_, action_dim_);

    fclose(f);

    // Allocate inference buffers (max layer size)
    int max_size = 0;
    for (auto& b : shared_blocks_) max_size = std::max(max_size, b.linear.out_features);
    for (auto& b : policy_blocks_) max_size = std::max(max_size, b.linear.out_features);
    max_size = std::max(max_size, output_layer_.out_features);
    buf_a_.resize(max_size);
    buf_b_.resize(max_size);

    loaded_ = true;
    LOG("Model loaded successfully. Max buffer size: %d", max_size);
    return true;
}

// ---- NeuralNet::infer ----
int NeuralNet::infer(const float* obs, int obs_size) const {
    if (!loaded_) return 0;

    // Shared head forward pass
    const float* input = obs;
    float* output = buf_a_.data();

    for (size_t i = 0; i < shared_blocks_.size(); ++i) {
        const auto& block = shared_blocks_[i];
        block.linear.forward(input, output);
        block.norm.forward(output);
        // ReLU in-place
        for (int j = 0; j < block.linear.out_features; ++j)
            if (output[j] < 0.f) output[j] = 0.f;

        // Swap buffers for next iteration
        input = output;
        output = (input == buf_a_.data()) ? buf_b_.data() : buf_a_.data();
    }

    // Policy head forward pass
    for (size_t i = 0; i < policy_blocks_.size(); ++i) {
        const auto& block = policy_blocks_[i];
        block.linear.forward(input, output);
        block.norm.forward(output);
        // ReLU
        for (int j = 0; j < block.linear.out_features; ++j)
            if (output[j] < 0.f) output[j] = 0.f;

        input = output;
        output = (input == buf_a_.data()) ? buf_b_.data() : buf_a_.data();
    }

    // Output layer (no ReLU, no LayerNorm)
    output_layer_.forward(input, output);

    // Softmax + argmax (deterministic)
    int n = output_layer_.out_features;
    float max_val = output[0];
    for (int i = 1; i < n; ++i)
        if (output[i] > max_val) max_val = output[i];

    // We only need argmax, skip full softmax computation
    int best_idx = 0;
    float best_val = output[0];
    for (int i = 1; i < n; ++i) {
        if (output[i] > best_val) {
            best_val = output[i];
            best_idx = i;
        }
    }

    return best_idx;
}

// ---- NeuralNet::get_action ----
const float* NeuralNet::get_action(int action_idx) const {
    if (action_idx < 0 || action_idx >= n_actions_) return nullptr;
    return action_lut_.data() + action_idx * action_dim_;
}

} // namespace wolvot
