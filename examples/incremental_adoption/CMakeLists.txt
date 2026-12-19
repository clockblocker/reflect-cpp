project(reflect-cpp-incremental-adoption-examples LANGUAGES CXX)

add_executable(rfl_example_01_single_category_dtos
    01_single_category_dtos.cpp
)
target_link_libraries(rfl_example_01_single_category_dtos PRIVATE reflectcpp)
add_test(NAME example_01_single_category_dtos
    COMMAND rfl_example_01_single_category_dtos
)

add_executable(rfl_example_02_exporter_only_docs
    02_runtime_tu.cpp
    02_exporter_only_docs.cpp
)
target_link_libraries(rfl_example_02_exporter_only_docs PRIVATE reflectcpp)
add_test(NAME example_02_exporter_only_docs
    COMMAND rfl_example_02_exporter_only_docs
)

add_executable(rfl_example_03_typed_handlers_bind_group
    03_typed_handlers_bind_group.cpp
)
target_link_libraries(rfl_example_03_typed_handlers_bind_group PRIVATE reflectcpp)
add_test(NAME example_03_typed_handlers_bind_group
    COMMAND rfl_example_03_typed_handlers_bind_group
)

add_executable(rfl_example_04_expand_and_retire_adapters
    04_expand_and_retire_adapters.cpp
)
target_link_libraries(rfl_example_04_expand_and_retire_adapters PRIVATE reflectcpp)
add_test(NAME example_04_expand_and_retire_adapters
    COMMAND rfl_example_04_expand_and_retire_adapters
)

add_executable(rfl_manifest_compat_cli
    manifest_compat_cli.cpp
)
target_link_libraries(rfl_manifest_compat_cli PRIVATE reflectcpp)
