// libFuzzer harness: drake::multibody::PackageMap::AddPackageXml, which parses a ROS package.xml
// (tinyxml2) to register a package. The API takes a path, so each input is written to a fresh
// mkstemp file under $TMPDIR (removed afterwards) and added to a fresh empty PackageMap; the
// resulting package is then looked up. Malformed manifests throw std::exception.
#include <unistd.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <string>

#include "drake/common/text_logging.h"
#include "drake/multibody/parsing/package_map.h"

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  drake::logging::set_log_level("off");
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  const char* tmp = std::getenv("TMPDIR");
  std::string path = std::string(tmp && *tmp ? tmp : "/tmp") + "/package-XXXXXX";
  int fd = mkstemp(path.data());
  if (fd < 0) return 0;
  size_t off = 0;
  while (off < size) {
    ssize_t n = write(fd, data + off, size - off);
    if (n <= 0) break;
    off += static_cast<size_t>(n);
  }
  close(fd);
  try {
    drake::multibody::PackageMap map = drake::multibody::PackageMap::MakeEmpty();
    map.AddPackageXml(path);
    for (const std::string& name : map.GetPackageNames()) {
      map.GetPath(name);
      map.GetDeprecated(name);
    }
  } catch (const std::exception&) {
  }
  unlink(path.c_str());
  return 0;
}
