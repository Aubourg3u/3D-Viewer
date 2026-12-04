#include "viewer/camera.hpp"

#include <glm/gtc/matrix_transform.hpp>

namespace viewer {

void OrbitCamera::orbit(float deltaX, float deltaY) {
    constexpr float sensitivity = 0.005f;
    constexpr float pitchLimit = 1.55334f;

    yaw_ -= deltaX * sensitivity;
    pitch_ += deltaY * sensitivity;
    if (pitch_ > pitchLimit) {
        pitch_ = pitchLimit;
    } else if (pitch_ < -pitchLimit) {
        pitch_ = -pitchLimit;
    }
}

glm::mat4 OrbitCamera::viewMatrix() const {
    const glm::vec3 position(
        radius_ * glm::cos(pitch_) * glm::sin(yaw_),
        radius_ * glm::sin(pitch_),
        radius_ * glm::cos(pitch_) * glm::cos(yaw_)
    );
    return glm::lookAt(
        position,
        glm::vec3(0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f)
    );
}

}
