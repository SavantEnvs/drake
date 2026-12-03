// libFuzzer harness: drake::yaml::LoadYamlString<T> into a Serializable struct
// covering scalars, sequences, maps, optionals, variants, Eigen matrices and the
// drake::schema Transform / stochastic Distribution types (yaml-cpp + Drake's
// YamlReadArchive). Invalid documents throw std::exception, which is expected.
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <Eigen/Dense>

#include "drake/common/name_value.h"
#include "drake/common/schema/stochastic.h"
#include "drake/common/schema/transform.h"
#include "drake/common/text_logging.h"
#include "drake/common/yaml/yaml_io.h"

namespace {

struct Inner {
  double x{0.0};
  std::string s;
  std::vector<int> ints;
  template <typename Archive>
  void Serialize(Archive* a) {
    a->Visit(DRAKE_NVP(x));
    a->Visit(DRAKE_NVP(s));
    a->Visit(DRAKE_NVP(ints));
  }
};

struct Other {
  int count{0};
  std::optional<std::string> label;
  template <typename Archive>
  void Serialize(Archive* a) {
    a->Visit(DRAKE_NVP(count));
    a->Visit(DRAKE_NVP(label));
  }
};

struct Doc {
  int i{0};
  double d{0.0};
  bool b{false};
  std::string str;
  std::vector<double> vec;
  std::map<std::string, Inner> m;
  std::optional<int> opt;
  std::variant<double, std::string, Inner, Other> var;
  Eigen::VectorXd ev;
  Eigen::Matrix3d em{Eigen::Matrix3d::Zero()};
  Eigen::Vector3d v3{Eigen::Vector3d::Zero()};
  drake::schema::Transform tf;
  drake::schema::DistributionVariant dist;
  drake::schema::DistributionVectorVariantX dvec;
  std::vector<Inner> inners;
  template <typename Archive>
  void Serialize(Archive* a) {
    a->Visit(DRAKE_NVP(i));
    a->Visit(DRAKE_NVP(d));
    a->Visit(DRAKE_NVP(b));
    a->Visit(DRAKE_NVP(str));
    a->Visit(DRAKE_NVP(vec));
    a->Visit(DRAKE_NVP(m));
    a->Visit(DRAKE_NVP(opt));
    a->Visit(DRAKE_NVP(var));
    a->Visit(DRAKE_NVP(ev));
    a->Visit(DRAKE_NVP(em));
    a->Visit(DRAKE_NVP(v3));
    a->Visit(DRAKE_NVP(tf));
    a->Visit(DRAKE_NVP(dist));
    a->Visit(DRAKE_NVP(dvec));
    a->Visit(DRAKE_NVP(inners));
  }
};

}  // namespace

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  // Process-global and never changed by an input: silence Drake's logger.
  drake::logging::set_log_level("off");
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1) return 0;
  const uint8_t flags = data[0];
  const std::string text(reinterpret_cast<const char*>(data + 1), size - 1);
  drake::yaml::LoadYamlOptions options;
  options.allow_yaml_with_no_cpp = (flags & 1) != 0;
  options.allow_cpp_with_no_yaml = (flags & 2) != 0;
  options.retain_map_defaults = (flags & 4) != 0;
  const std::optional<std::string> child_name =
      (flags & 8) ? std::optional<std::string>("doc") : std::nullopt;
  try {
    Doc doc = drake::yaml::LoadYamlString<Doc>(text, child_name, std::nullopt,
                                               options);
    // Exercise the consumers of the parsed schema values too.
    try {
      (void)doc.tf.GetDeterministicValue();
    } catch (const std::exception&) {
    }
    try {
      std::unique_ptr<drake::schema::DistributionVector> v =
          drake::schema::ToDistributionVector(doc.dvec);
      (void)v->Mean();
      (void)drake::schema::Mean(doc.dist);
    } catch (const std::exception&) {
    }
    (void)drake::yaml::SaveYamlString(doc);
  } catch (const std::exception&) {
  }
  return 0;
}
