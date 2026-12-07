"""Baseline review driver tests; no filesystem writes."""
import unittest
from tools.prepare_baseline_review import build_driver, CASES, INCLUDES


class BaselineReviewTests(unittest.TestCase):
    def test_keeps_baseline_headers_and_main_without_new_api_tests(self):
        header = '#include "app/MainWindow.h"\nusing namespace youngcraft;\n'
        main = 'int main(int argc, char **argv) { return run(argc, argv); }\n#include "test_smoke.moc"\n'
        old = header + 'class SmokeTest final : public QObject { Q_OBJECT };\nvoid newerApiTest() {}\n' + main
        result = build_driver(old)
        self.assertTrue(result.startswith(header))
        self.assertTrue(result.endswith(main))
        self.assertNotIn('newerApiTest', result)
        for name in CASES:
            self.assertIn('void ' + name + '();', result)
        for name in INCLUDES:
            self.assertIn('#include "' + name + '"', result)

    def test_rejects_unexpected_baseline_source(self):
        with self.assertRaises(ValueError):
            build_driver('int main() {}')


if __name__ == '__main__':
    unittest.main()
