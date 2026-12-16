# The overlay port of this repository: it installs the checkout it lives in (ports/<name>/../..), so a clone can be
# used without waiting for a release or for the port in the vcpkg registry:
#
#   vcpkg install exponentialcms-client-cpp --overlay-ports=<clone>/ports
#
# The port for the vcpkg registry, which takes a released tag from GitHub, is in vcpkg/upstream/.
vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

get_filename_component(SOURCE_PATH "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DEXPONENTIALCMS_CPP_BUILD_TESTS=OFF
        -DEXPONENTIALCMS_CPP_BUILD_EXAMPLES=OFF
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(PACKAGE_NAME ExponentialCMSCpp CONFIG_PATH lib/cmake/ExponentialCMSCpp)
vcpkg_fixup_pkgconfig()

file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE-MIT" "${SOURCE_PATH}/LICENSE-LGPL-2.1-or-later"
                                  "${SOURCE_PATH}/LICENSE-GPL-2.0-or-later")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
