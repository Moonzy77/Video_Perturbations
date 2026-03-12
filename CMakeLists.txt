cmake_minimum_required(VERSION 3.16)
project(videonoise LANGUAGES CXX)

# Проект собирается на C++17.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS OFF CACHE BOOL "Disable compile_commands.json export" FORCE)

# OpenCV используется для чтения, обработки и записи кадров.
find_package(OpenCV REQUIRED)

# Основной исполняемый файл.
add_executable(videonoise
    src/main.cpp
    src/videonoise.cpp
    src/perturbations.cpp
)

# Локальные заголовки и include-директории OpenCV.
target_include_directories(videonoise PRIVATE src)
target_include_directories(videonoise PRIVATE ${OpenCV_INCLUDE_DIRS})
target_link_libraries(videonoise PRIVATE ${OpenCV_LIBS})

# Включаем строгие предупреждения компилятора.
if (MSVC)
    target_compile_options(videonoise PRIVATE /W4)
else()
    target_compile_options(videonoise PRIVATE -Wall -Wextra -Wpedantic)
endif()
