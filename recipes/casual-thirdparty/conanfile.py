from conan import ConanFile
from conan.tools.files import get, copy
import os

class CasualThirdpartyConan(ConanFile):
    name = "casual-thirdparty"
    version = "1.9"

    def source(self):
        source_info = self.conan_data["sources"][self.version]
        get(self, **source_info, strip_root=True)

    def package(self):
        print(os.path.join(self.source_folder, "rapidjson", "include"))
        print(os.path.join(self.package_folder, "rapidjson", "include"))
        copy(self, "rapidjson/*.h", src=os.path.join(self.source_folder, "rapidjson", "include"),
            dst=os.path.join(self.package_folder, "include"))