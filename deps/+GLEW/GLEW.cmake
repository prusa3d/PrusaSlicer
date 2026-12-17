add_cmake_project(
  GLEW
  URL https://github.com/nigels-com/glew/releases/download/glew-2.3.1/glew-2.3.1.zip
  URL_HASH SHA256=09e0083ae46930aba9b53e72c92ee1a557e24ed393526fec26cb0ebabd834720
  SOURCE_SUBDIR build/cmake
  # GLEW is already bundled with Emscripten SDK
  EMSCRIPTEN_EXCLUDED ON
  CMAKE_ARGS
    -DBUILD_UTILS=OFF
)
