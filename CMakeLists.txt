cmake_minimum_required(VERSION 3.20)
project(PkPDF LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_path(MuPDF_INCLUDE_DIR NAMES mupdf/fitz.h REQUIRED)
find_library(MuPDF_LIBRARY NAMES mupdf REQUIRED)

add_executable(PkPDF
    src/main.cpp
    src/viewer_window.cpp
    src/viewer_menus.cpp
    src/viewer_dialogs.cpp
    src/viewer_settings.cpp
    src/page_model.cpp
    src/page_list.cpp
    src/page_preview.cpp
    src/pdf_document.cpp
)
target_compile_features(PkPDF PRIVATE cxx_std_20)
set_target_properties(PkPDF PROPERTIES AUTOMOC ON CXX_EXTENSIONS OFF)
target_include_directories(PkPDF SYSTEM PRIVATE "${MuPDF_INCLUDE_DIR}")
target_link_libraries(PkPDF PRIVATE Qt6::Widgets "${MuPDF_LIBRARY}")
