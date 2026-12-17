# Ryujinx reference implementations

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

## Default Mii characters

`src/game/mii.c` follows Ryujinx's appearance parameters for the six
default Mii characters and its `CharInfo` wire format. In database
queries, source flag `2` selects the defaults and flag `1` selects the
empty personal database. If the output buffer is too small, the service
returns `BufferTooSmall` and the number of entries it wrote.

The host assigns each default Mii a stable creation ID so the game can
recognize it across sessions. This implementation includes no firmware
models, personal Mii data, or Mii editor.

**Upstream sources**

- `src/Ryujinx.HLE/HOS/Services/Mii/DatabaseImpl.cs`
- `src/Ryujinx.HLE/HOS/Services/Mii/Types/CharInfo.cs`
- `src/Ryujinx.HLE/HOS/Services/Mii/Types/CharInfoElement.cs`
- `src/Ryujinx.HLE/HOS/Services/Mii/Types/CreateId.cs`
- `src/Ryujinx.HLE/HOS/Services/Mii/Types/DefaultMii.cs`
- `src/Ryujinx.HLE/HOS/Services/Mii/Types/StoreData.cs`
- `src/Ryujinx.HLE/HOS/Services/Mii/Helper.cs`
- `src/Ryujinx.HLE/HOS/Services/Mii/ResultCode.cs`

## Random Mii generation

Nabbit follows the filtering, weighted appearance selection, color
mapping, and feature placement rules in `CoreData.BuildRandom`.
`src/game/mii_tables.h` stores the original little-endian integer tables
as byte arrays with explicit entry counts. Repeated entries retain their
original weights. The arrays omit unused zero padding.

The host supplies the random numbers. Each generated Mii gets a random
UUID as its creation ID. Generation never reuses a default Mii ID or
adds a record to the personal database.

**Upstream sources**

- `src/Ryujinx.HLE/HOS/Services/Mii/StaticService/IDatabaseService.cs`
- `src/Ryujinx.HLE/HOS/Services/Mii/Types/CoreData.cs`
- `src/Ryujinx.HLE/HOS/Services/Mii/Types/RandomMiiConstants.cs`
- `src/Ryujinx.HLE/HOS/Services/Mii/Types/Age.cs`
- `src/Ryujinx.HLE/HOS/Services/Mii/Types/Gender.cs`
- `src/Ryujinx.HLE/HOS/Services/Mii/Types/Race.cs`
- `src/Ryujinx.HLE/HOS/Services/Mii/UtilityImpl.cs`

## Applet storage

Nabbit follows Ryujinx's handling of reads, writes, size queries, and
result codes. Reads and writes stop at the end of the storage buffer.
The host limits each allocation to 1 MiB. A storage object and its
accessors share a reference-counted buffer protected by a mutex.

**Upstream sources**

- `src/Ryujinx.HLE/HOS/Services/Am/AppletAE/IStorageAccessor.cs`
- `src/Ryujinx.HLE/HOS/Services/Am/ResultCode.cs`

## Controller support applet

The applet uses the argument and result structures from
`HOS/Applets/Controller`. Its data queues and completion event follow
`ILibraryAppletAccessor`. This implementation handles only controller
support mode.

The host counts players based on connected input devices and player
assignments. If the assignments do not satisfy the request, Nabbit
opens the input settings. Canceling the request returns result code `2`.

**Upstream sources**

- `src/Ryujinx.HLE/HOS/Applets/Controller/ControllerApplet.cs`
- `src/Ryujinx.HLE/HOS/Applets/Controller/ControllerSupportArgHeader.cs`
- `src/Ryujinx.HLE/HOS/Applets/Controller/ControllerSupportArgPrivate.cs`
- `src/Ryujinx.HLE/HOS/Applets/Controller/ControllerSupportResultInfo.cs`
- `src/Ryujinx.HLE/HOS/Services/Am/AppletAE/AllSystemAppletProxiesService/LibraryAppletCreator/ILibraryAppletAccessor.cs`
