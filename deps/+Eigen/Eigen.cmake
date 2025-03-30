add_cmake_project(Eigen
    URL "https://gitlab.com/libeigen/eigen/-/archive/3.3.7/eigen-3.3.7.zip"
    URL_HASH SHA256=4815118c085ff1d5a21f62218a3b2ac62555e9b8d7bacd5093892398e7a92c4b
    CMAKE_ARGS
      -DCMAKE_POLICY_VERSION_MINIMUM=3.5
)
