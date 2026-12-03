// libFuzzer harness: drake::geometry::internal::ReadObj on an in-memory OBJ mesh (an
// InMemoryMesh MeshSource, as Mesh/Convex shapes from model files use), via tinyobjloader.
// The first byte selects the triangulate / vertices_only flags. Errors throw std::exception.
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>

#include <Eigen/Dense>

#include "drake/common/memory_file.h"
#include "drake/common/text_logging.h"
#include "drake/geometry/in_memory_mesh.h"
#include "drake/geometry/mesh_source.h"
#include "drake/geometry/read_obj.h"

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  drake::logging::set_log_level("off");
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1) return 0;
  const bool triangulate = data[0] & 1;
  const bool vertices_only = data[0] & 2;
  std::string contents(reinterpret_cast<const char*>(data + 1), size - 1);
  try {
    drake::geometry::MeshSource source(drake::geometry::InMemoryMesh{
        drake::MemoryFile(std::move(contents), ".obj", "fuzz.obj")});
    drake::geometry::internal::ReadObj(source, Eigen::Vector3d(1, 1, 1),
                                       triangulate, vertices_only);
  } catch (const std::exception&) {
  }
  return 0;
}
