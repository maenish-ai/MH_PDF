import unittest
from compare_book_benchmarks import compare
from test_validate_book_benchmark import report


class ComparisonTests(unittest.TestCase):
    def test_regression_policy(self):
        before, after = report(), report()
        after['ocrMs'] = 11000
        self.assertTrue(compare(before, after, 200)['passed'])
        self.assertFalse(compare(before, after, 200, max_slowdown=0.05)['passed'])
        after['wordErrorRate'] = 0.31
        self.assertFalse(compare(before, after, 200)['checks']['wordErrorRate'])
        after = report()
        del after['sampledAppPeakWorkingSetBytes']
        self.assertFalse(compare(before, after, 200)['checks']['sampledAppPeakWorkingSetBytes'])
        with self.assertRaises(ValueError):
            compare(before, after, 200, max_peak_growth=-1)


if __name__ == '__main__':
    unittest.main()
