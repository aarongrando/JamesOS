# SPDX-License-Identifier: GPL-3.0-only
"""Check host profile selection without compiling a second set of fixtures."""
import os
import unittest
from unittest.mock import patch

from app_profile import SWITCHES, app_flags, app_profiles, instrument_flags


class AppProfileTests(unittest.TestCase):
    def setUp(self):
        env = patch.dict(os.environ, {}, clear=True)
        env.start()
        self.addCleanup(env.stop)
        self.flags = ['-O2', '-DBR_AUDIO_FOREGROUND_FIXED8_PLAN=0',
                      '-DBR_PRODUCT=BR_PRODUCT_ID_SMK37', '-DFM1_PAIR_STREAM_HOST_TEST=1']

    def test_instrument_replaces_the_old_planner_without_changing_the_input(self):
        original = list(self.flags)
        result = app_flags(self.flags, default='instrument')
        self.assertEqual(self.flags, original)
        self.assertEqual(result[:3], [original[0], *original[2:]])
        self.assertEqual(result.count('-DBR_TEST_INSTRUMENT_AUDIO=1'), 1)
        for name in SWITCHES:
            self.assertEqual([x for x in result if x.partition('=')[0] == '-D' + name],
                             ['-D' + name + '=1'])

    def test_project_defaults_are_unchanged_and_accept_the_same_override(self):
        self.assertEqual(app_flags(self.flags, default='historical'), self.flags)
        os.environ['BR_HOST_APP_PROFILE'] = 'instrument'
        self.assertEqual(app_flags(self.flags, default='historical'), instrument_flags(self.flags))

    def test_replay_does_not_disable_instrument_only_cases(self):
        os.environ['BR_HOST_APP_PROFILE'] = 'historical'
        self.assertEqual(app_flags(self.flags, default='instrument'), self.flags)
        self.assertIn('-DBR_MIDI_CLOCK=1', instrument_flags(self.flags))

    def test_dual_cases_run_both_profiles_unless_one_is_named(self):
        both = [('instrument', instrument_flags(self.flags)), ('historical', self.flags)]
        self.assertEqual(app_profiles(self.flags), both)
        for name, flags in both:
            os.environ['BR_HOST_APP_PROFILE'] = name
            self.assertEqual(app_profiles(self.flags), [(name, flags)])
        os.environ['BR_HOST_APP_PROFILE'] = 'typo'
        with self.assertRaisesRegex(ValueError, 'BR_HOST_APP_PROFILE'):
            app_profiles(self.flags)

    def test_unknown_override_and_conflicting_defines_fail_loudly(self):
        os.environ['BR_HOST_APP_PROFILE'] = 'typo'
        with self.assertRaisesRegex(ValueError, 'BR_HOST_APP_PROFILE'):
            app_flags(self.flags, default='historical')
        os.environ['BR_HOST_EXTRA_DEFINES'] = '-DBR_MODEL_MOD=0'
        with self.assertRaisesRegex(ValueError, 'BR_MODEL_MOD'):
            instrument_flags(self.flags)
        os.environ['BR_HOST_EXTRA_DEFINES'] = '-DBR_MODEL_MOD=1 -DOTHER=0'
        self.assertIn('-DBR_MODEL_MOD=1', instrument_flags(self.flags))


if __name__ == '__main__':
    unittest.main()
