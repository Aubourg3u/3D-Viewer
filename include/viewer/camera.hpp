#pragma once

#include <glm/glm.hpp>

namespace viewer {

class OrbitCamera {
public:
    void orbit(float deltaX, float deltaY);
    void zoom(float wheelDelta);
    glm::mat4 viewMatrix() const;
    float distance() const noexcept;

private:
    float yaw_ = glm::radians(45.0f);
    float pitch_ = glm::radians(25.0f);
    float radius_ = 3.0f;
};

}
