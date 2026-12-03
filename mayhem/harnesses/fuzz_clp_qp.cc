// libFuzzer harness: drake::solvers::ClpSolver::Solve on an LP/QP that the
// fuzzer builds through the public MathematicalProgram API. Programs with a
// quadratic cost and *no* linear constraints are deliberately reachable: that
// is the CLP barrier+crossover path fixed upstream in 1f47920006 (#25055).
#include <cstddef>
#include <cstdint>

#include <Eigen/Dense>
#include <fuzzer/FuzzedDataProvider.h>

#include "drake/common/text_logging.h"
#include "drake/solvers/clp_solver.h"
#include "drake/solvers/mathematical_program.h"

namespace {
double Coef(FuzzedDataProvider* fdp) {
  // Bounded coefficients: the harness builds the program, not the fuzzer's
  // raw doubles, so NaN/inf coefficients (rejected by MathematicalProgram's
  // own checks) don't swamp the corpus.
  return fdp->ConsumeFloatingPointInRange<double>(-100.0, 100.0);
}
}  // namespace

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  drake::logging::set_log_level("off");
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  FuzzedDataProvider fdp(data, size);
  using drake::solvers::MathematicalProgram;
  try {
    MathematicalProgram prog;
    const int n = fdp.ConsumeIntegralInRange<int>(1, 6);
    auto x = prog.NewContinuousVariables(n, "x");
    const uint8_t mode = fdp.ConsumeIntegral<uint8_t>();
    if (mode & 1) {
      // Quadratic cost 0.5 x'Qx + b'x with Q = A'A (PSD, as CLP requires).
      const int k = fdp.ConsumeIntegralInRange<int>(1, 6);
      Eigen::MatrixXd A(k, n);
      for (int r = 0; r < k; ++r)
        for (int c = 0; c < n; ++c) A(r, c) = Coef(&fdp);
      Eigen::VectorXd b(n);
      for (int c = 0; c < n; ++c) b(c) = Coef(&fdp);
      prog.AddQuadraticCost(A.transpose() * A, b, x, /*is_convex=*/true);
    }
    if (mode & 2) {
      Eigen::VectorXd c(n);
      for (int i = 0; i < n; ++i) c(i) = Coef(&fdp);
      prog.AddLinearCost(c, Coef(&fdp), x);
    }
    if (mode & 4) {
      Eigen::VectorXd lb(n), ub(n);
      for (int i = 0; i < n; ++i) {
        lb(i) = Coef(&fdp);
        ub(i) = fdp.ConsumeBool() ? lb(i) + std::abs(Coef(&fdp))
                                  : std::numeric_limits<double>::infinity();
      }
      prog.AddBoundingBoxConstraint(lb, ub, x);
    }
    const int m = fdp.ConsumeIntegralInRange<int>(0, 4);
    for (int r = 0; r < m; ++r) {
      Eigen::RowVectorXd a(n);
      for (int i = 0; i < n; ++i) a(i) = Coef(&fdp);
      const int kind = fdp.ConsumeIntegralInRange<int>(0, 2);
      const double lo = Coef(&fdp);
      if (kind == 0) {
        prog.AddLinearEqualityConstraint(a, lo, x);
      } else if (kind == 1) {
        prog.AddLinearConstraint(a, lo, lo + std::abs(Coef(&fdp)), x);
      } else {
        prog.AddLinearConstraint(a, -std::numeric_limits<double>::infinity(),
                                 lo, x);
      }
    }
    drake::solvers::ClpSolver solver;
    if (!solver.available()) return 0;
    drake::solvers::MathematicalProgramResult result = solver.Solve(prog);
    (void)result.is_success();
    if (result.is_success()) (void)result.GetSolution(x);
  } catch (const std::exception&) {
  }
  return 0;
}
