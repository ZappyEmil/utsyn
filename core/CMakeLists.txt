idf_component_register(SRC_DIRS "src" "third_party" INCLUDE_DIRS "include")
target_compile_options(${COMPONENT_LIB} PRIVATE -O2)
