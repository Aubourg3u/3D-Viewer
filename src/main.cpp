#include <vector>
#include <iostream>
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <cstdio>
#include <cmath>

void onFramebufferResize(GLFWwindow* window, int width, int height) {
    glViewport(0, 0, width, height);
}

const char* vertexSrc = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
uniform mat2 uRotation;
void main() {
    gl_Position = vec4(uRotation * aPos.xy, aPos.z, 1.0);
}
)";

const char* fragmentSrc = R"(
#version 330 core
out vec4 FragColor;
uniform vec4 uColor;
void main() {
    FragColor = uColor;
}
)";

GLuint compileShader(GLenum type, const char* source) {
    // 1. créer l'objet shader        -> glCreateShader(type)
    GLuint shader = glCreateShader(type);

    // 2. lui donner le texte         -> glShaderSource(shader, 1, &source, nullptr)
    glShaderSource(shader, 1, &source, nullptr);
    // 3. compiler                    -> glCompileShader(shader)
    glCompileShader(shader);
    // 4. demander si ça a marché     -> glGetShaderiv(shader, GL_COMPILE_STATUS, &ok)
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    // 5. si échec : récupérer le message -> glGetShaderInfoLog(shader, taille, nullptr, buffer)
    if (ok == GL_FALSE) {
        GLint maxLength = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &maxLength);

        std::vector<GLchar> errorLog(maxLength);
        glGetShaderInfoLog(shader, maxLength, nullptr, errorLog.data());
        glDeleteShader(shader); // Don't leak the shader.

        std::cerr << "Shader compilation error:\n" << errorLog.data() << std::endl;
        return 0;
    }
    //    l'afficher sur stderr, supprimer le shader (glDeleteShader), renvoyer 0
    // 6. sinon renvoyer le shader
    return shader;
}


int main() {

    if (!glfwInit()) {
        std::fprintf(stderr, "Failed to init glfw\n");
        return 1;
    }

    std::printf("Initiation complete\n");

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(1280, 720, "OpenGL", nullptr, nullptr); // Windowed
    if (!window) {
        std::fprintf(stderr, "Failed to create GLFW window\n");
        glfwTerminate();
        return 1;
    }

    glfwMakeContextCurrent(window);

    if (!gladLoadGL(glfwGetProcAddress)) {
        std::fprintf(stderr, "Failed to init glad\n");
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;      
    }

    std::printf("OpenGL Version: %s\n", (const char*)glGetString(GL_VERSION));
    std::printf("OpenGL Renderer: %s\n", (const char*)glGetString(GL_RENDERER));

    glfwSetFramebufferSizeCallback(window, onFramebufferResize);

    int fbWidth, fbHeight;
    glfwGetFramebufferSize(window, &fbWidth, &fbHeight);
    glViewport(0, 0, fbWidth, fbHeight);

    GLuint vertexShader = compileShader(GL_VERTEX_SHADER, vertexSrc);
    GLuint fragmentShader = compileShader(GL_FRAGMENT_SHADER, fragmentSrc);

    if (vertexShader == 0 || fragmentShader == 0) {
        glDeleteShader(vertexShader);
        glDeleteShader(fragmentShader);
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    GLuint shaderProgram = glCreateProgram();
    glAttachShader(shaderProgram, vertexShader);
    glAttachShader(shaderProgram, fragmentShader);
    glLinkProgram(shaderProgram);

    GLint linked = 0;
    glGetProgramiv(shaderProgram, GL_LINK_STATUS, &linked);
    if (linked == GL_FALSE) {
        GLint maxLength = 0;
        glGetProgramiv(shaderProgram, GL_INFO_LOG_LENGTH, &maxLength);

        std::vector<GLchar> errorLog(maxLength);
        glGetProgramInfoLog(shaderProgram, maxLength, nullptr, errorLog.data());
        glDeleteProgram(shaderProgram);
        glDeleteShader(vertexShader);
        glDeleteShader(fragmentShader);

        std::cerr << "Shader program linking error:\n" << errorLog.data() << std::endl;
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);


    float vertices[] = {
        -0.5f, -0.5f, 0.0f, // Bottom-left
         0.5f, -0.5f, 0.0f, // Bottom-right
         0.5f,  0.5f, 0.0f  // Top-center
    };

    GLuint vao;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    
    GLuint vbo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);

    GLint colorLoc = glGetUniformLocation(shaderProgram, "uColor");
    GLint rotationLoc = glGetUniformLocation(shaderProgram, "uRotation");
    
    while (!glfwWindowShouldClose(window))
    {
        glfwPollEvents();

        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        }

        glClearColor(0.12f, 0.13f, 0.16f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        glUseProgram(shaderProgram);
        float time = static_cast<float>(glfwGetTime());
        float cosine = std::cos(time);
        float sine = std::sin(time);
        glm::mat2 rotation(cosine, sine, -sine, cosine);
        glUniformMatrix2fv(rotationLoc, 1, GL_FALSE, &rotation[0][0]);
        glUniform4f (colorLoc, std::sin(time)* 0.5f + 0.5f, 0.5f, 0.2f, 1.0f);
        glBindVertexArray(vao);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        glfwSwapBuffers(window);
    }

    glDeleteBuffers(1, &vbo);
    glDeleteVertexArrays(1, &vao);

    glDeleteProgram(shaderProgram);

    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}