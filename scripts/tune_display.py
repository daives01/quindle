"""Tune the X4 Pro display driver, inflaters and JPEG decoder."""
Import("env")


def tune_uc8279(build_env, node):
    # Retain the existing size budget by limiting inlining and code cloning.
    optimized = build_env.Clone()
    optimized.Append(CCFLAGS=["-O3", "-fno-inline-small-functions", "-fno-ipa-cp-clone", "-fstack-usage"])
    return optimized.Object(node)


env.AddBuildMiddleware(tune_uc8279, "*/FreeInkDisplay/src/driver/Uc8279X4Driver.cpp")


def tune_decoder(build_env, node):
    optimized = build_env.Clone()
    optimized.Append(CCFLAGS=["-O2"])
    return optimized.Object(node)


for source in ("*/uzlib/src/tinflate.c", "*/miniz/src/miniz_impl.c", "*/JPEGDEC/src/JPEGDEC.cpp"):
    env.AddBuildMiddleware(tune_decoder, source)
