import unittest

import numpy as np

import pal


class PALTests(unittest.TestCase):
    def test_line(self):
        lines = pal.encode(np.ones((3, 1248, 3)))
        self.assertEqual(lines.shape, (3, 1536))
        np.testing.assert_allclose(lines[:, :113], -0.3)
        np.testing.assert_allclose(lines[:, 113:134], 0)
        np.testing.assert_allclose(lines[:, 252:1500], 0.7)
        np.testing.assert_allclose(lines[:, 1500:], 0)
        for row in lines:
            edges = np.diff(np.signbit(row[134:188]))
            self.assertIn(edges.sum(), (19, 20))

    def test_red_and_phase_tracking(self):
        rgb = np.zeros((8, pal.WIDTH, 3))
        rgb[..., 0] = 1
        # Remove pairs of lines so the first burst has a new phase.
        x, phase, sign, uv = pal.receive(pal.encode(rgb)[2:] + 0.04)
        np.testing.assert_allclose(uv[:, 100:-100, 0], -0.147407, atol=0.002)
        np.testing.assert_allclose(uv[:, 100:-100, 1], 0.614777, atol=0.002)
        decoded = pal.rgb_from(x, phase, sign, uv)
        np.testing.assert_allclose(decoded[:, 100:-100], rgb[2:, 100:-100], atol=0.005)

    def test_missing_burst(self):
        with self.assertRaises(ValueError):
            pal.receive(np.zeros((2, 1536)))

    def test_false_color(self):
        lines = pal.encode(pal.pattern()[128:136])
        uv = pal.receive(lines)[-1]
        region = np.s_[1:-1, 48:-48]
        self.assertGreater(np.std(uv[region]), 0.1)
        self.assertLess(np.std(pal.comb(uv)[region]), 0.003)

    def test_vertical_detail_loss(self):
        # An isolated line of colour vanishes from its original location.
        uv = np.zeros((5, 1, 2))
        uv[2, 0, 0] = 0.4
        np.testing.assert_allclose(pal.comb(uv)[:, 0, 0], [0, 0.2, 0, 0.2, 0])


if __name__ == "__main__":
    unittest.main()
