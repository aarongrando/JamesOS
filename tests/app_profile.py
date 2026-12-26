# SPDX-License-Identifier: GPL-3.0-only
"""Select the four instrument switches for compatible app fixtures only."""
import os

SWITCHES = ('BR_MIDI_CLOCK', 'BR_FX_GLOBAL_DELAY', 'BR_MODEL_MOD',
            'BR_AUDIO_FOREGROUND_FIXED8_PLAN')


def instrument_flags(flags):
    """Apply the four app switches without changing unrelated flags or DSP objects."""
    keys = {'-D' + name for name in SWITCHES}
    for extra in os.environ.get('BR_HOST_EXTRA_DEFINES', '').split():
        key, _, value = extra.partition('=')
        if key in keys and value not in ('', '1'):
            raise ValueError(f'{extra} conflicts with the instrument profile')
    return ([f for f in flags if f.partition('=')[0] not in keys] +
            ['-D' + name + '=1' for name in SWITCHES] + ['-DBR_TEST_INSTRUMENT_AUDIO=1'])


def app_flags(flags, *, default):
    """Only cases with both instrument and historical coverage may switch."""
    selected = os.environ.get('BR_HOST_APP_PROFILE', default)
    if selected == 'historical':
        return list(flags)
    if selected != 'instrument':
        raise ValueError('BR_HOST_APP_PROFILE must be instrument or historical')
    return instrument_flags(flags)


def app_profiles(flags):
    """[(profile, flags)] for a case that covers both: the instrument settings, then the
    historical ones. BR_HOST_APP_PROFILE keeps only the named one."""
    selected = os.environ.get('BR_HOST_APP_PROFILE')
    names = ('instrument', 'historical') if selected is None else (selected,)
    return [(name, app_flags(flags, default=name)) for name in names]
