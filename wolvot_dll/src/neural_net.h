#pragma once
// ============================================================
// neural_net.h — Pure C++ neural network inference
// No external dependencies (no ONNX, no PyTorch, no nothing)
// Implements: Linear + LayerNorm + ReLU + Softmax + argmax
// ============================================================

#include <vector>
#include <string>

namespace wolvot {

// A single dense (fully connected) layer: y = Wx + b
struct LinearLayer {
    int in_features;
    int out_features;
    std::vector<float> weight;  // [out_features * in_features], row-major
    std::vector<float> bias;    // [out_features]

    void forward(const float* input, float* output) const;
};

// Layer normalization: y = gamma * (x - mean) / sqrt(var + eps) + beta
struct LayerNormLayer {
    int features;
    std::vector<float> gamma;  // [features]
    std::vector<float> beta;   // [features]
    float eps = 1e-5f;

    void forward(float* data) const; // in-place
};

// Complete neural network: shared_head + policy_head
class NeuralNet {
public:
    bool load(const std::string& weights_path);

    // Run inference on observation vector, returns action index
    int infer(const float* obs, int obs_size) const;

    // Get the action lookup table entry for a given index
    const float* get_action(int action_idx) const;
    int get_num_actions() const { return n_actions_; }
    int get_action_dim() const { return action_dim_; }

    bool is_loaded() const { return loaded_; }

private:
    // Network layers (shared head then policy, interleaved Linear/LayerNorm)
    struct Block {
        LinearLayer linear;
        LayerNormLayer norm;
    };

    std::vector<Block> shared_blocks_;
    std::vector<Block> policy_blocks_;
    LinearLayer output_layer_;  // final Linear before softmax

    // Action lookup table
    int n_actions_ = 0;
    int action_dim_ = 8;
    std::vector<float> action_lut_; // [n_actions * action_dim]

    bool loaded_ = false;

    // Temp buffers to avoid allocation during inference
    mutable std::vector<float> buf_a_;
    mutable std::vector<float> buf_b_;
};

} // namespace wolvot
