gtest_dep = dependency('gtest', main: true, disabler: true, required: false)
gmock_dep = dependency('gmock', disabler: true, required: false)
if not gtest_dep.found() or not gmock_dep.found()
    gtest_proj = import('cmake').subproject('googletest', required: false)
    if gtest_proj.found()
        gtest_dep = declare_dependency(
            dependencies: [
                dependency('threads'),
                gtest_proj.dependency('gtest'),
                gtest_proj.dependency('gtest_main'),
            ],
        )
        gmock_dep = gtest_proj.dependency('gmock')
    else
        assert(
            not get_option('tests').enabled(),
            'Googletest is required if tests are enabled',
        )
    endif
endif

if get_option('openpower-pel-extension').allowed()
    subdir('openpower-pels')
endif
if get_option('amd-event-log').allowed()
    subdir('amd-event-log')
endif

tests = [
    'extensions_test',
    'lg2_test',
    'log_manager_dbus_tests',
    'remote_logging_test_address',
    'remote_logging_test_config',
    'remote_logging_test_port',
    'sdtest',
    'serialization_test_path',
    'serialization_test_properties',
]
foreach t : tests
    test(
        'test_' + t.underscorify(),
        executable(
            'test-' + t.underscorify(),
            t + '.cpp',
            'common.cpp',
            '../phosphor-rsyslog-config/server-conf.cpp',
            dependencies: [
                conf_h_dep,
                gmock_dep,
                gtest_dep,
                log_manager_deps,
                pdi_dep,
                phosphor_logging_dep,
            ],
            include_directories: include_directories('..', '../gen'),
            link_with: log_manager_lib,
        ),
    )
endforeach

# lg2_logger.cpp is compiled into this test (instead of linking the shared
# library) and listed after the test source so that the static initializer in
# the test runs before the dynamic initializers of lg2_logger.cpp.
test(
    'test_lg2_static_init',
    executable(
        'test-lg2_static_init',
        'lg2_static_init_test.cpp',
        '../lib/lg2_logger.cpp',
        dependencies: [libsystemd_dep, sdbusplus_dep],
        include_directories: phosphor_logging_includes,
    ),
    env: ['LG2_FORCE_STDERR=1'],
)

log_create_extensions_test = executable(
    'test-log-create-extensions',
    'log_create_extensions_test.cpp',
    '../log_create_extensions.cpp',
    dependencies: [
        conf_h_dep,
        gtest_dep,
        nlohmann_json_dep,
        pdi_dep,
        sdbusplus_dep,
    ],
    include_directories: include_directories('..'),
)
test('test_log_create_extensions', log_create_extensions_test)

subdir('failures')

tests_non_parallel = [
    'elog_quiesce_test',
    'elog_update_ts_test',
    'elog_errorwrap_test',
]

foreach t : tests_non_parallel
    test(
        'test_' + t.underscorify(),
        executable(
            'test-' + t.underscorify(),
            t + '.cpp',
            'common.cpp',
            '../phosphor-rsyslog-config/server-conf.cpp',
            dependencies: [
                conf_h_dep,
                gmock_dep,
                gtest_dep,
                log_manager_deps,
                phosphor_logging_dep,
            ],
            include_directories: include_directories('..', '../gen'),
            link_with: log_manager_lib,
        ),
        is_parallel: false,
    )
endforeach
