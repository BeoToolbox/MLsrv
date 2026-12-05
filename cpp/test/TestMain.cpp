// C++ port: entry point of mlsrv_tests (replaces the xUnit runner). Runs the tests one after the other (TTimer works
// with a shared list, as DisableTestParallelization in the C# tests). Optional argument: run only tests whose
// "Suite.Name" contains it. Exit code 0 = all passed.
#include "TestRunner.h"

#include <cstdio>
#include <exception>
#include <string>

int main(int argc, char** argv)
{
    const std::string filter = argc > 1 ? argv[1] : "";
    int passed = 0, failed = 0;
    for (const auto& test : testrunner::Registry())
    {
        const std::string name = std::string(test.Suite) + "." + test.Name;
        if (!filter.empty() && name.find(filter) == std::string::npos)
            continue;
        try
        {
            test.Function();
            passed++;
        }
        catch (const std::exception& e)
        {
            failed++;
            std::printf("FAIL %s\n     %s\n", name.c_str(), e.what());
        }
        catch (...)
        {
            failed++;
            std::printf("FAIL %s\n     unknown exception\n", name.c_str());
        }
    }
    std::printf("%d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
