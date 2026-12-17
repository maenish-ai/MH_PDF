import unittest
from validate_book_benchmark import validate, FIXTURE


def report():
    return {'fixture': FIXTURE, 'requestedPages': 200, 'recognizedPages': 200, 'bilingualPages': 200,
            'checkpointPages': 10, 'checkpointEditPreserved': True, 'characterErrorRate': 0.2,
            'wordErrorRate': 0.3, 'importMs': 500, 'ocrMs': 10000, 'exportMs': 300, 'passed': True,
            'sampledAppPeakWorkingSetBytes': 1000000, 'memoryScope': 'MaenPDF process only; excludes child OCR processes'}


class BenchmarkTests(unittest.TestCase):
    def test_independent_acceptance(self):
        data = report()
        self.assertTrue(validate(data, 200)['passed'])
        self.assertFalse(validate(data, 500)['passed'])
        self.assertFalse(validate(data, 200, max_peak=999999)['passed'])
        self.assertFalse(validate(data, 200, max_ocr_ms=9999)['passed'])
        data['recognizedPages'] = 199
        self.assertFalse(validate(data, 200)['passed'])
        data = report()
        data['characterErrorRate'] = 0.31
        self.assertFalse(validate(data, 200)['passed'])
        data['characterErrorRate'] = float('nan')
        with self.assertRaises(ValueError):
            validate(data, 200)
        data = report()
        data['recognizedPages'] = True
        with self.assertRaises(ValueError):
            validate(data, 200)


if __name__ == '__main__':
    unittest.main()
