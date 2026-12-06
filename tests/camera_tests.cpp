#include "viewer/camera.hpp"

#include <glm/gtc/matrix_inverse.hpp>

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

float cameraRadius(const viewer::OrbitCamera& camera) {
    const glm::mat4 cameraTransform = glm::inverse(camera.viewMatrix());
    return glm::length(glm::vec3(cameraTransform[3]));
}

bool matricesDiffer(const glm::mat4& left, const glm::mat4& right) {
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            if (std::abs(left[column][row] - right[column][row]) > 0.0001f) {
                return true;
            }
        }
    }
    return false;
}

void testOrbitChangesView() {
    viewer::OrbitCamera camera;
    const glm::mat4 initialView = camera.viewMatrix();

    camera.orbit(120.0f, -45.0f);
    require(matricesDiffer(initialView, camera.viewMatrix()),
        "Mouse orbit did not change the camera view.");
}

void testWheelDirectionAndBounds() {
    viewer::OrbitCamera camera;
    const float initialRadius = cameraRadius(camera);

    camera.zoom(1.0f);
    const float zoomedInRadius = cameraRadius(camera);
    require(zoomedInRadius < initialRadius, "Positive wheel input did not zoom in.");

    camera.zoom(-1.0f);
    require(std::abs(cameraRadius(camera) - initialRadius) < 0.001f,
        "Negative wheel input did not zoom out.");

    camera.zoom(10000.0f);
    const float minimumRadius = cameraRadius(camera);
    require(minimumRadius >= 0.349f && minimumRadius <= 0.351f,
        "Zoom did not reach the configured minimum camera distance.");

    camera.zoom(-10000.0f);
    require(cameraRadius(camera) <= 80.001f, "Zoom exceeded the maximum camera distance.");
}

void testOrbitPitchRemainsBounded() {
    viewer::OrbitCamera camera;
    camera.orbit(0.0f, 100000.0f);
    const glm::mat4 view = camera.viewMatrix();

    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            require(std::isfinite(view[column][row]), "Camera view became non-finite after a large orbit.");
        }
    }
}

}

int main() {
    try {
        testOrbitChangesView();
        testWheelDirectionAndBounds();
        testOrbitPitchRemainsBounded();
    } catch (const std::exception& error) {
        std::cerr << "Camera test failed: " << error.what() << '\n';
        return 1;
    }

    std::cout << "Camera tests passed.\n";
    return 0;
}
