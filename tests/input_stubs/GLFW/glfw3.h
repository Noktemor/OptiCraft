#pragma once
#ifdef __cplusplus
extern "C" {
#endif
typedef struct GLFWwindow GLFWwindow;
#define GLFW_PRESS 1
#define GLFW_RELEASE 0
#define GLFW_MOUSE_BUTTON_1 0
#define GLFW_MOUSE_BUTTON_LAST 7
#define GLFW_KEY_SPACE 32
#define GLFW_KEY_W 87
#define GLFW_KEY_A 65
#define GLFW_KEY_S 83
#define GLFW_KEY_D 68
#define GLFW_KEY_Q 81
#define GLFW_KEY_LEFT_SHIFT 340
#define GLFW_KEY_LEFT_CONTROL 341
#define GLFW_KEY_RIGHT_CONTROL 345
#define GLFW_KEY_LAST 348
int glfwGetKey(GLFWwindow*,int);
int glfwGetMouseButton(GLFWwindow*,int);
void glfwGetCursorPos(GLFWwindow*,double*,double*);
#ifdef __cplusplus
}
#endif
