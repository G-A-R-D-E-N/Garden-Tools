import type { HelpTopic } from '../help/helpTopic';
import { matching, oneOf, startsWith, type Hints, type Section } from '../record/recordModel';

export const SOUND_TYPES = ['SNDR', 'SOUN', 'MUSC', 'MUST'] as const;
export type SoundType = (typeof SOUND_TYPES)[number];

export const SOUND_NAMES: Record<SoundType, string> = { SNDR: 'Sound descriptor', SOUN: 'Sound marker', MUSC: 'Music type', MUST: 'Music track' };

export const AUDIO_FILE_BASES = ['Sounds', 'RateOfFireFile'];
export const MUSIC_FILE_BASES = ['TrackFileName', 'FinaleFileName'];

export const FILE_BASES: Partial<Record<SoundType, string[]>> = { SNDR: AUDIO_FILE_BASES, MUST: MUSIC_FILE_BASES };

const MUSIC_FLAGS = ['Plays One Selection', 'Abrupt Transition', 'Cycle Tracks', 'Maintain Track Order', 'Unknown 4', 'Ducks Current Track', "Doesn't Queue"]
  .map((name, bit) => ({ bit, name }));


export const SOUND_LAYOUTS: Record<SoundType, { sections: Section[]; hints: Hints }> = {
  SNDR: {
    sections: [
      { id: 'general', title: 'General', match: oneOf('EDID', 'Notes', 'ItemCount', 'DescriptorType', 'Category', 'OutputModel', 'AlternateSoundFor', 'BaseDescriptor', 'Descriptors') },
      { id: 'files', title: 'Sound files', hint: 'The audio files this descriptor plays. Use Check format to read a file and compare it with the format the game usually expects.',
        match: oneOf(...AUDIO_FILE_BASES, 'RateOfFireRpm') },
      { id: 'playback', title: 'Playback', match: oneOf('Looping', 'Sidechain', 'ValuesUnknown', 'RumbleSendValue', 'FrequencyShift', 'FrequencyVariance', 'Priority', 'DbVariance', 'StaticAttenuation') },
    ],
    hints: {
      Sounds: { label: 'Sound file' },
      Descriptors: { label: 'Descriptors', list: true, always: true },
      RateOfFireFile: { label: 'Rate of fire file' },
      RateOfFireRpm: { label: 'Rate of fire (rounds per minute)' },
      DbVariance: { label: 'Volume variance (dB)' },
      StaticAttenuation: { label: 'Static attenuation' },
      Looping: { label: 'Looping flags' },
    },
  },
  SOUN: {
    sections: [
      { id: 'general', title: 'General', match: oneOf('EDID', 'SoundDescriptor') },
      { id: 'repeat', title: 'Repeat', match: startsWith('Repeat') },
      { id: 'bounds', title: 'Bounds', match: matching(/^Bound/) },
    ],
    hints: {
      SoundDescriptor: { label: 'Sound descriptor' },
      RepeatStackable: { label: 'Repeat stackable' },
    },
  },
  MUSC: {
    sections: [
      { id: 'general', title: 'General', match: oneOf('EDID', 'Flags', 'Priority', 'Ducking', 'FadeDuration') },
      { id: 'tracks', title: 'Tracks', hint: 'The music tracks this type plays, in order.', match: oneOf('Tracks') },
    ],
    hints: {
      Flags: { flags: MUSIC_FLAGS },
      Ducking: { label: 'Ducking (dB x100)', note: 'How far other music is turned down while this plays. 100 is 1 dB.' },
      FadeDuration: { label: 'Fade duration (seconds)' },
      Tracks: { label: 'Tracks', list: true, always: true },
    },
  },
  MUST: {
    sections: [
      { id: 'general', title: 'General', match: oneOf('EDID', 'TrackType', 'Duration', 'FadeOut') },
      { id: 'files', title: 'Music files', hint: 'The track file and the finale played when it ends. Use Check format to read a file and compare it with the usual format.',
        match: oneOf(...MUSIC_FILE_BASES) },
      { id: 'loop', title: 'Loop', match: startsWith('Loop') },
      { id: 'cues', title: 'Cue points', hint: 'Times in seconds where the game may switch to another track.', match: oneOf('CuePoints', 'CuePoint'), custom: true },
      { id: 'tracks', title: 'Tracks', hint: 'For a palette track, the tracks it chooses from.', match: oneOf('Tracks') },
    ],
    hints: {
      Duration: { label: 'Duration (seconds)' },
      FadeOut: { label: 'Fade-out (seconds)' },
      LoopBegins: { label: 'Loop begins (seconds)' },
      LoopEnds: { label: 'Loop ends (seconds)' },
      LoopCount: { label: 'Loop count' },
      Tracks: { label: 'Tracks', list: true, always: true },
    },
  },
};

export const SOUND_HELP_TOPICS: readonly HelpTopic[] = [
  {
    id: 'sound-overview',
    title: 'Sound descriptors',
    body: 'A sound descriptor names the audio files for one sound and how it plays: volume, pitch variation, looping and which category it belongs to. Other records point to the descriptor, not to the file. A sound marker is the older form and only points to a descriptor.',
    related: ['sound-format', 'sound-music'],
  },
  {
    id: 'sound-format',
    title: 'Sound file format',
    body: 'Most sound files in the base game are 44100 Hz or 48000 Hz, 16-bit, in .wav or .xwm format, and a few use other rates. This screen can read a sound file and tell you when it is different. The warning is advice. The game does not require 44100 Hz, so a file that gets a warning may still work.',
    related: ['sound-overview'],
  },
  {
    id: 'sound-music',
    title: 'Music types and tracks',
    body: 'A music type is what the game asks to play, such as combat or exploration music. It lists music tracks, a priority and how much it turns down other music. A music track is one file, a palette that picks from other tracks, or a stretch of silence. Its cue points mark where the game may move to the next track, and its conditions decide when it can play.',
    related: ['sound-overview', 'sound-format'],
  },
];
