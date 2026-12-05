#include "viewer/app.hpp"

#include <exception>
#include <iostream>

int main() {
    try {
        viewer::Application application;
        return application.run();
    } catch (const std::exception& error) {
        std::cerr << "Application error: " << error.what() << '\n';
        return 1;
    }
}
