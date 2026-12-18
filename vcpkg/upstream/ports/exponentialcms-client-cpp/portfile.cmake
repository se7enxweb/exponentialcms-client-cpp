vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO se7enxweb/exponentialcms-client-cpp
    REF "v${VERSION}"
    SHA512 ba54a6527a6613347c25dff2060263195e1ef75debb6606445f757a0a7db3b8dd3588797ac092a7165f245a1c9321c9d3ff74ce1f5c31489ae9deff6669f4168
    HEAD_REF main
)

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
