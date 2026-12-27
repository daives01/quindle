"""Tune the X4 Pro UC8279 driver."""
Import("env")


def tune_uc8279(build_env, node):
    # Retain the existing size budget by limiting inlining and code cloning.
    optimized = build_env.Clone()
    optimized.Append(CCFLAGS=["-O3", "-fno-inline-small-functions", "-fno-ipa-cp-clone", "-fstack-usage"])
    return optimized.Object(node)


env.AddBuildMiddleware(tune_uc8279, "*/FreeInkDisplay/src/driver/Uc8279X4Driver.cpp")
