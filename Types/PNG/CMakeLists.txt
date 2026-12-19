include(type)
create_type(PNG)

if (APPCUI_IMAGE_CODECS) # libpng is not built for wasm32-emscripten, where the viewer falls back to AppCUI
    find_package(PNG REQUIRED)
    target_link_libraries(PNG PRIVATE PNG::PNG)
    target_compile_definitions(PNG PRIVATE GVIEW_PNG_USE_LIBPNG)
endif()
