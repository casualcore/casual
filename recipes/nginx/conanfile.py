from conan import ConanFile
from conan.tools.files import get,chdir
from conan.tools.env import Environment
import os
import shlex
import re

class NginxConan(ConanFile):
    __doc__ = """
    Use conan source path_to_file
    """
    name = "nginx"
    version = "1.30.9"
    description = "Robust, small and high-performance HTTP server and reverse proxy"
    license = "2-clause BSD-like license"
    topics = ("server", "http", "proxy")
    
    settings = "os", "compiler", "build_type", "arch"

    destination = os.path.join( os.getenv("CASUAL_CONAN_DEPENDENCIES", os.path.join( os.getenv("CASUAL_MAKE_SOURCE_ROOT","."),"../casual-conan-dependencies")), "direct_deploy", "nginx")

    def source(self):
        source_info = self.conan_data["sources"][self.version]

        pattern = re.compile(f"#define NGINX_VERSION\s+\"{self.version}\"") 
        found = False
        try:
            with open(f"{self.destination}/src/core/nginx.h", encoding="utf-8") as f:
                found = any(pattern.search(line) for line in f)
        except FileNotFoundError:
            pass

        if not found:
            get(self, **source_info, destination=self.destination, strip_root=True)
        else:
            self.output.info(f"nginx {self.version} was already downloaded.")

    def build(self): 

        module_flag = "--add-module"
        path = os.getenv("CASUAL_MAKE_SOURCE_ROOT",".")
        mod = f"{path}/middleware/http/source/inbound/nginx/plugin/"

        prefix = os.getenv('CASUAL_HOME', '/opt/casual') + '/nginx'

        cmd = shlex.join(["./configure", 
                          f"--prefix={prefix}", 
                          "--with-debug",
                          "--with-cc-opt=-Wno-deprecated",
                          "--without-http_rewrite_module",
                          f"{module_flag}={os.path.abspath(mod)}"
                          ])
 
        with chdir(self, self.destination):
            self.run( cmd, env="conanbuild")
            self.run("make -j", env="conanbuild")
            self.run("make install", env="conanbuild")
            self.run(f"cp {os.getenv('CASUAL_MAKE_SOURCE_ROOT', '.')}/thirdparty/nginx/nginx.conf {prefix}/conf/nginx.conf", env="conanbuild")


