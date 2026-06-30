#pragma once
// ============================================================
// math_util.h — Vector / matrix math for observations
// ============================================================

#include <cmath>
#include <array>
#include <cstring>

namespace wolvot {

struct Vec3 {
    float x, y, z;

    Vec3() : x(0), y(0), z(0) {}
    Vec3(float x, float y, float z) : x(x), y(y), z(z) {}

    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator-() const { return {-x, -y, -z}; }

    float dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    float length() const { return std::sqrt(x * x + y * y + z * z); }
};

// 3x3 rotation matrix stored column-major: columns are forward, left, up
struct RotMat {
    Vec3 forward;  // column 0
    Vec3 left;     // column 1
    Vec3 up;       // column 2

    // Transpose-multiply: R^T * v (transforms world-space vector to local-space)
    Vec3 dot(const Vec3& v) const {
        return {
            forward.x * v.x + forward.y * v.y + forward.z * v.z,
            left.x    * v.x + left.y    * v.y + left.z    * v.z,
            up.x      * v.x + up.y      * v.y + up.z      * v.z
        };
    }
};

// Convert Euler angles (pitch, yaw, roll) to rotation matrix
// Matches PhysicsObject._euler_to_rotation in Python
inline RotMat euler_to_rotmat(float pitch, float yaw, float roll) {
    float CP = std::cos(pitch), SP = std::sin(pitch);
    float CY = std::cos(yaw),   SY = std::sin(yaw);
    float CR = std::cos(roll),  SR = std::sin(roll);

    RotMat r;
    // Forward (column 0)
    r.forward.x = CP * CY;
    r.forward.y = CP * SY;
    r.forward.z = SP;

    // Left (column 1)
    r.left.x = CY * SP * SR - CR * SY;
    r.left.y = SY * SP * SR + CR * CY;
    r.left.z = -CP * SR;

    // Up (column 2)
    r.up.x = -CR * CY * SP - SR * SY;
    r.up.y = -CR * SY * SP + SR * CY;
    r.up.z = CP * CR;

    return r;
}

} // namespace wolvot
