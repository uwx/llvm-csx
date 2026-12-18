import os
import lit.formats

config.name = "llvm-csx"
# The internal shell: fixtures use POSIX-ish pipelines and Windows paths, and
# an external shell would mangle both.
config.test_format = lit.formats.ShTest(execute_external=False)
config.suffixes = [".ll"]
config.excludes = ["Inputs"]
config.test_source_root = os.path.dirname(os.path.abspath(__file__))
config.test_exec_root = os.path.join(config.llvm_obj_root, "test")

config.substitutions.append(("llvm-csx ", config.llvm_csx + " "))
# Quote both paths: the Windows SDK path contains spaces, and the runner's
# PATH may be in a form a native Windows process cannot use.
config.substitutions.append(("csx-harness ",
    '"%s" "%s" ' % (config.csx_dotnet, config.csx_harness_dll)))
config.substitutions.append(("FileCheck ", config.filecheck + " "))

# `not` is resolved through PATH by the shell; LLVM_TOOLS_DIR is where CI
# puts the utilities that LLVM release archives do not ship.
tool_dirs = [config.llvm_tools_dir, os.environ.get("LLVM_TOOLS_DIR", "")]
config.environment["PATH"] = os.pathsep.join(
    [d for d in tool_dirs if d] + [os.environ.get("PATH", "")])
