"""Check that startup notices persist across launches and dismiss independently of reports."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class StartupReportTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which('c++'), 'C++ compiler unavailable')
    def test_failure_notice_lifecycle(self):
        with tempfile.TemporaryDirectory(prefix='retuned-report-') as directory:
            root = Path(directory)
            source = root / 'check.cpp'
            source.write_text('''
#include "startup_report.h"
#include <cassert>
#include <string_view>
using namespace RetunedFrontend::StartupReport;
int main(int argc, char** argv) {
    Initialize(std::filesystem::path(argv[1]) / "native-game.json");
    const std::string_view action = argv[2];
    if (action == "clean") { assert(!Pending()); assert(Report().empty()); }
    if (action == "fail") Record("test failure");
    if (action == "dismiss") {
        assert(Pending()); assert(Report().find("test failure") != std::string::npos);
        Dismiss(); assert(!Pending());
    }
    if (action == "reopen") {
        assert(!Pending()); assert(Report().find("test failure") != std::string::npos);
        Record("new failure"); assert(Pending());
        assert(Report().find("new failure") != std::string::npos);
    }
}
''')
            executable = root / 'check'
            subprocess.run(['c++', '-std=c++17', '-I', str(ROOT / 'tools/frontend'),
                            str(source), '-o', str(executable)], check=True)
            for action in ('clean', 'clean', 'fail', 'dismiss', 'reopen'):
                subprocess.run([str(executable), str(root / 'config'), action], check=True)


if __name__ == '__main__':
    unittest.main()
