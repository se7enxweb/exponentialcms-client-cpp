# The Conan 2 recipe of this checkout: conan create . --test-folder conan/test_package
# (the recipe prepared for ConanCenter, which takes a released tag, is in conan/recipes/).
#
# SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
# SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
import os

from conan import ConanFile
from conan.tools.build import check_min_cppstd
from conan.tools.cmake import CMake, CMakeDeps, CMakeToolchain, cmake_layout
from conan.tools.files import copy, load, rmdir


class ExponentialCMSClientCppConan(ConanFile):
    name = "exponentialcms-client-cpp"
    description = "Standard C++ client of the Exponential CMS content REST API, generated from the kernel's headless contract"
    license = "MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later"
    url = "https://github.com/se7enxweb/exponentialcms-client-cpp"
    homepage = "https://github.com/se7enxweb/exponentialcms-client-cpp"
    topics = ("exponential", "cms", "rest", "openapi", "headless")
    package_type = "library"
    settings = "os", "arch", "compiler", "build_type"
    options = {"shared": [True, False], "fPIC": [True, False], "with_curl": [True, False]}
    default_options = {"shared": False, "fPIC": True, "with_curl": True}
    exports_sources = ("CMakeLists.txt", "VERSION", "cmake/*", "include/*", "src/*", "examples/*", "LICENSE*",
                       "LICENSING.md", "README.md", "CHANGELOG.md")

    def set_version(self):
        self.version = self.version or load(self, os.path.join(self.recipe_folder, "VERSION")).strip()

    def config_options(self):
        if self.settings.os == "Windows":
            del self.options.fPIC

    def configure(self):
        if self.options.shared:
            self.options.rm_safe("fPIC")

    def layout(self):
        cmake_layout(self)

    def requirements(self):
        self.requires("nlohmann_json/3.11.3", transitive_headers=True)
        if self.options.with_curl:
            self.requires("libcurl/[>=7.78.0 <9]")

    def validate(self):
        check_min_cppstd(self, 17)

    def generate(self):
        tc = CMakeToolchain(self)
        tc.cache_variables["EXPONENTIALCMS_CPP_WITH_CURL"] = bool(self.options.with_curl)
        tc.cache_variables["EXPONENTIALCMS_CPP_BUILD_TESTS"] = False
        tc.cache_variables["EXPONENTIALCMS_CPP_BUILD_EXAMPLES"] = False
        tc.generate()
        CMakeDeps(self).generate()

    def build(self):
        cmake = CMake(self)
        cmake.configure()
        cmake.build()

    def package(self):
        for name in ("LICENSE-MIT", "LICENSE-LGPL-2.1-or-later", "LICENSE-GPL-2.0-or-later"):
            copy(self, name, self.source_folder, os.path.join(self.package_folder, "licenses"))
        CMake(self).install()
        rmdir(self, os.path.join(self.package_folder, "lib", "cmake"))
        rmdir(self, os.path.join(self.package_folder, "lib", "pkgconfig"))
        rmdir(self, os.path.join(self.package_folder, "share"))

    def package_info(self):
        self.cpp_info.set_property("cmake_file_name", "ExponentialCMSCpp")
        self.cpp_info.set_property("cmake_target_name", "ExponentialCMSCpp::ExponentialCMSCpp")
        self.cpp_info.set_property("pkg_config_name", "exponentialcms-cpp")
        self.cpp_info.libs = ["exponentialcms-cpp"]
        self.cpp_info.requires = ["nlohmann_json::nlohmann_json"]
        if self.options.with_curl:
            self.cpp_info.requires.append("libcurl::libcurl")
        if self.settings.os in ("Linux", "FreeBSD"):
            self.cpp_info.system_libs = ["pthread"]
