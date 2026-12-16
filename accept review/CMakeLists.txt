cmake_minimum_required(VERSION 3.16)
project(accept_review_backend LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(LOCAL_DROGON_PG_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/../.deps/drogon-pg")
if(EXISTS "${LOCAL_DROGON_PG_PREFIX}/lib/cmake/Drogon/DrogonConfig.cmake")
    list(PREPEND CMAKE_PREFIX_PATH "${LOCAL_DROGON_PG_PREFIX}")
endif()

find_package(Drogon CONFIG REQUIRED)
find_package(OpenSSL REQUIRED)

add_executable(accept_review_server
    web-backend-connector.cpp
    login.cpp
    signup.cpp
    shop.cpp
)

target_include_directories(accept_review_server PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(accept_review_server PRIVATE Drogon::Drogon OpenSSL::Crypto)
target_compile_options(accept_review_server PRIVATE -Wall -Wextra)
