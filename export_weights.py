"""
export_weights.py — Extract Wolvot v4 model weights to a raw binary format
that the C++ DLL can load directly.

Output: wolvot_weights.bin
Format:
  [4 bytes] magic = 0x574F4C56 ("WOLV")
  [4 bytes] version = 1
  [4 bytes] obs_size = 109
  [4 bytes] n_actions
  [4 bytes] n_shared_layers (4)
  [4 bytes] n_policy_layers (4)
  [4 bytes] shared_layer_sizes[0..3] (each 4 bytes = 16 bytes total)
  [4 bytes] policy_layer_sizes[0..3] (each 4 bytes = 16 bytes total)
  Then for each layer in order (shared_head then policy):
    [4 bytes] type: 0=Linear, 1=LayerNorm
    [4 bytes] in_features (for Linear) or features (for LayerNorm)
    [4 bytes] out_features (for Linear) or 0 (for LayerNorm)
    [N * 4 bytes] weight data (float32, row-major)
    [M * 4 bytes] bias data (float32)
  Action lookup table:
    [4 bytes] n_actions
    [4 bytes] action_dim (8)
    [n_actions * 8 * 4 bytes] lookup table (float32)
"""

import os
import sys
import struct
import numpy as np
import torch

# Add parent dir to path so we can import the bot modules
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from discrete_policy import DiscreteFF
from your_act import LookupAction

OBS_SIZE = 109
SHARED_LAYER_SIZES = [1024, 1024, 1024, 1024]
POLICY_LAYER_SIZES = [1024, 1024, 1024, 1024]

def main():
    cur_dir = os.path.dirname(os.path.abspath(__file__))
    device = torch.device("cpu")

    action_parser = LookupAction()
    n_actions = len(action_parser._lookup_table)
    print(f"Action table size: {n_actions}")

    # Build and load model
    policy = DiscreteFF(OBS_SIZE, n_actions, SHARED_LAYER_SIZES, POLICY_LAYER_SIZES, device)

    shared_head_path = os.path.join(cur_dir, "SHARED_HEAD.LT")
    policy_path = os.path.join(cur_dir, "POLICY.LT")

    policy.shared_head.load_state_dict(
        torch.load(shared_head_path, map_location=device, weights_only=False).state_dict()
    )
    policy.policy.load_state_dict(
        torch.load(policy_path, map_location=device, weights_only=False).state_dict()
    )

    print("Model loaded successfully.")

    # Verify with a test input
    test_input = torch.randn(1, OBS_SIZE)
    with torch.no_grad():
        test_output = policy.get_output(test_input)
        test_action = test_output.argmax().item()
    print(f"Test inference: action_idx={test_action}")

    # Export weights
    out_path = os.path.join(cur_dir, "wolvot_weights.bin")
    total_params = 0

    with open(out_path, "wb") as f:
        # Header
        f.write(struct.pack("<I", 0x574F4C56))  # magic "WOLV"
        f.write(struct.pack("<I", 1))            # version
        f.write(struct.pack("<I", OBS_SIZE))
        f.write(struct.pack("<I", n_actions))
        f.write(struct.pack("<I", len(SHARED_LAYER_SIZES)))
        f.write(struct.pack("<I", len(POLICY_LAYER_SIZES)))

        for s in SHARED_LAYER_SIZES:
            f.write(struct.pack("<I", s))
        for s in POLICY_LAYER_SIZES:
            f.write(struct.pack("<I", s))

        def write_sequential(seq, name):
            nonlocal total_params
            for i, layer in enumerate(seq):
                if isinstance(layer, torch.nn.Linear):
                    w = layer.weight.detach().cpu().numpy()  # [out, in]
                    b = layer.bias.detach().cpu().numpy()    # [out]
                    f.write(struct.pack("<I", 0))  # type = Linear
                    f.write(struct.pack("<I", w.shape[1]))  # in_features
                    f.write(struct.pack("<I", w.shape[0]))  # out_features
                    f.write(w.astype(np.float32).tobytes())
                    f.write(b.astype(np.float32).tobytes())
                    total_params += w.size + b.size
                    print(f"  {name}[{i}] Linear({w.shape[1]}, {w.shape[0]}): {w.size + b.size} params")

                elif isinstance(layer, torch.nn.LayerNorm):
                    gamma = layer.weight.detach().cpu().numpy()
                    beta = layer.bias.detach().cpu().numpy()
                    f.write(struct.pack("<I", 1))  # type = LayerNorm
                    f.write(struct.pack("<I", gamma.shape[0]))  # features
                    f.write(struct.pack("<I", 0))  # unused
                    f.write(gamma.astype(np.float32).tobytes())
                    f.write(beta.astype(np.float32).tobytes())
                    total_params += gamma.size + beta.size
                    print(f"  {name}[{i}] LayerNorm({gamma.shape[0]}): {gamma.size + beta.size} params")

                elif isinstance(layer, (torch.nn.ReLU, torch.nn.Softmax)):
                    pass  # No params, handled in C++ code
                else:
                    print(f"  WARNING: Unknown layer type {type(layer)} at {name}[{i}]")

        print("\nShared Head:")
        write_sequential(policy.shared_head, "shared_head")
        print("\nPolicy Head:")
        write_sequential(policy.policy, "policy")

        # Action lookup table
        lut = action_parser._lookup_table.astype(np.float32)
        f.write(struct.pack("<I", lut.shape[0]))  # n_actions
        f.write(struct.pack("<I", lut.shape[1]))  # action_dim (8)
        f.write(lut.tobytes())
        print(f"\nAction LUT: {lut.shape[0]} x {lut.shape[1]}")

    file_size = os.path.getsize(out_path)
    print(f"\nTotal parameters: {total_params:,}")
    print(f"Output file: {out_path}")
    print(f"File size: {file_size:,} bytes ({file_size / 1024 / 1024:.2f} MB)")

    # Verification: load the binary and run inference to compare
    print("\n--- Verification ---")
    verify_export(out_path, policy, test_input, test_action, n_actions)


def verify_export(bin_path, policy, test_input, expected_action, n_actions):
    """Load the exported binary and verify inference matches PyTorch."""
    with open(bin_path, "rb") as f:
        magic = struct.unpack("<I", f.read(4))[0]
        assert magic == 0x574F4C56, f"Bad magic: {hex(magic)}"
        version = struct.unpack("<I", f.read(4))[0]
        obs_size = struct.unpack("<I", f.read(4))[0]
        na = struct.unpack("<I", f.read(4))[0]
        n_shared = struct.unpack("<I", f.read(4))[0]
        n_policy = struct.unpack("<I", f.read(4))[0]
        shared_sizes = [struct.unpack("<I", f.read(4))[0] for _ in range(n_shared)]
        policy_sizes = [struct.unpack("<I", f.read(4))[0] for _ in range(n_policy)]

        print(f"obs_size={obs_size}, n_actions={na}, shared={shared_sizes}, policy={policy_sizes}")

        def read_sequential(f, name):
            layers = []
            while True:
                pos = f.tell()
                type_bytes = f.read(4)
                if len(type_bytes) < 4:
                    break
                layer_type = struct.unpack("<I", type_bytes)[0]

                # Peek: if this is the action LUT marker, rewind and stop
                in_f = struct.unpack("<I", f.read(4))[0]
                out_f = struct.unpack("<I", f.read(4))[0]

                if layer_type == 0:  # Linear
                    w = np.frombuffer(f.read(out_f * in_f * 4), dtype=np.float32).reshape(out_f, in_f)
                    b = np.frombuffer(f.read(out_f * 4), dtype=np.float32)
                    layers.append(('linear', w, b))
                elif layer_type == 1:  # LayerNorm
                    gamma = np.frombuffer(f.read(in_f * 4), dtype=np.float32)
                    beta = np.frombuffer(f.read(in_f * 4), dtype=np.float32)
                    layers.append(('layernorm', gamma, beta))
                else:
                    f.seek(pos)
                    break
            return layers

        # Read all layers for shared + policy
        all_layers = []
        while True:
            pos = f.tell()
            peek = f.read(4)
            if len(peek) < 4:
                break
            val = struct.unpack("<I", peek)[0]
            if val == na:
                # This is the action LUT
                f.seek(pos)
                break
            f.seek(pos)
            layer_type = struct.unpack("<I", f.read(4))[0]
            in_f = struct.unpack("<I", f.read(4))[0]
            out_f = struct.unpack("<I", f.read(4))[0]

            if layer_type == 0:  # Linear
                w = np.frombuffer(f.read(out_f * in_f * 4), dtype=np.float32).reshape(out_f, in_f).copy()
                b = np.frombuffer(f.read(out_f * 4), dtype=np.float32).copy()
                all_layers.append(('linear', w, b))
            elif layer_type == 1:  # LayerNorm
                gamma = np.frombuffer(f.read(in_f * 4), dtype=np.float32).copy()
                beta = np.frombuffer(f.read(in_f * 4), dtype=np.float32).copy()
                all_layers.append(('layernorm', gamma, beta))

    # Run manual forward pass
    x = test_input.numpy().flatten()
    for name, *params in all_layers:
        if name == 'linear':
            w, b = params
            x = w @ x + b
        elif name == 'layernorm':
            gamma, beta = params
            mean = x.mean()
            var = x.var()
            x = (x - mean) / np.sqrt(var + 1e-5) * gamma + beta
            x = np.maximum(x, 0)  # ReLU follows LayerNorm

    # Last layer has softmax (no ReLU after last LayerNorm... actually last layer is Linear->Softmax)
    # The all_layers should end with the final Linear, then we apply softmax
    exp_x = np.exp(x - x.max())
    probs = exp_x / exp_x.sum()
    action_idx = probs.argmax()

    print(f"PyTorch action: {expected_action}")
    print(f"Binary  action: {action_idx}")
    print(f"Match: {'YES' if action_idx == expected_action else 'NO'}")

    if action_idx != expected_action:
        # Compare probabilities
        with torch.no_grad():
            pt_probs = policy.get_output(test_input).numpy().flatten()
        diff = np.abs(pt_probs - probs).max()
        print(f"Max probability difference: {diff:.8f}")
        print(f"PyTorch top-5: {np.argsort(pt_probs)[-5:][::-1]}")
        print(f"Binary  top-5: {np.argsort(probs)[-5:][::-1]}")


if __name__ == "__main__":
    main()
