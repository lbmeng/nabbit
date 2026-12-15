# Ryujinx audio reference

Nabbit adapts code from [alula/Ryujinx](https://github.com/alula/Ryujinx)
at commit `1df6c07f78c4c3b8c7fc679d7466f79a10c2d496` under the MIT
license. The game build copies [LICENSE.txt](LICENSE.txt) to
`licenses/Ryujinx.txt`.

## Audio delay

`src/game/audio_delay.c` adapts the Ryujinx `Delay` effect to Nabbit's
floating-point mixer. It implements the effect parameters, feedback
matrix, low-pass filter, and delay ring buffer.

The Ryujinx parameter comments specify Q15. The processing code in both
projects uses 14 fractional bits. The ring buffer wraps at `count - 1`.
Mono and low-frequency effects (LFE) channels use independent feedback.
Nabbit also preserves the six-channel mapping used before `REV11`.

Nabbit limits parameter values and allocation sizes. The game adapter
rejects invalid updates without disturbing the current state. It frees
the delay state when the effect is replaced or the game exits.

**Upstream sources**

- `src/Ryujinx.Audio/Renderer/Parameter/Effect/DelayParameter.cs`
- `src/Ryujinx.Audio/Renderer/Dsp/State/DelayState.cs`
- `src/Ryujinx.Audio/Renderer/Dsp/Command/DelayCommand.cs`
- `src/Ryujinx.Audio/Renderer/Dsp/Effect/DelayLine.cs`
- `src/Ryujinx.Audio/Renderer/Dsp/DataSourceHelper.cs`
- `src/Ryujinx.Audio/Renderer/Server/BehaviourContext.cs`
