from conan import ConanFile

class ModuleEslProject(ConanFile):
    python_requires = "conan_template/[^5.0.6]@robotkernel/stable"
    python_requires_extend = "conan_template.RobotkernelConanFile"

    name = "module_sock_raw"
    description = "robotkernel module to provide SOCK_RAW as robotkernel stream."
    url = "https://rmc-github.robotic.dlr.de/robotkernel/module_sock_raw"
    exports_sources = ["*", "!.gitignore"]
    requires = [ "robotkernel/[~6]@robotkernel/unstable" ]

    def source(self):
        self.run(f"sed 's/AC_INIT(.*/AC_INIT([{self.name}], [{self.version}], [{self.author}])/' configure.ac.in > configure.ac")

