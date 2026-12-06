// C++ port of MLsysDev.cs.
// Original: unit MLsysDev – the 13 device classes (parent TMLgenericDevice, size 0xD8; the unit does not use the 4
// extra bytes). Each constructor (VMT +0x80) calls the inherited Create (0x41d6e28) and then sets source (+0x54),
// IR link byte (+0x55), Beo4 key (+0x56), IR bytes 0/2 (+0x57/+0x58), audio (+0x59), +0x5a = 1 and the name (+0x50).
// The overridden key slots (+0x68…+0x7c) only call the inherited method (call 0x41d80ec… ; ret), as in the original.
// Meaning of the Beo4 codes (0x80 TV, 0x81 Radio, 0x92 CD …) per the usual Beo4 key assignment (Assumption).
#pragma once

#include "MLgenDev.h"

namespace mlsrv {

/// <summary>Original: TMLradioDevice (method table 0x41d5428), constructor 0x41d6334.</summary>
class MLSRV_CPP_API TMLradioDevice final : public TMLgenericDevice
{
public:
    TMLradioDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>VMT +0x78, 0x41d63b0: calls the inherited method only.</summary>
    void StepUp() override { TMLgenericDevice::StepUp(); }

    /// <summary>VMT +0x7c, 0x41d63b8: calls the inherited method only.</summary>
    void StepDown() override { TMLgenericDevice::StepDown(); }
};

/// <summary>Original: TMLcdDevice (method table 0x41d5558), constructor 0x41d63c0.</summary>
class MLSRV_CPP_API TMLcdDevice final : public TMLgenericDevice
{
public:
    TMLcdDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>VMT +0x68, 0x41d643c: calls the inherited method only.</summary>
    void Play() override { TMLgenericDevice::Play(); }

    /// <summary>VMT +0x6c, 0x41d6444: calls the inherited method only.</summary>
    void Stop() override { TMLgenericDevice::Stop(); }

    /// <summary>VMT +0x70, 0x41d6464: calls the inherited method only.</summary>
    void Wind() override { TMLgenericDevice::Wind(); }

    /// <summary>VMT +0x74, 0x41d645c: calls the inherited method only.</summary>
    void Rewind() override { TMLgenericDevice::Rewind(); }

    /// <summary>VMT +0x78, 0x41d644c: calls the inherited method only.</summary>
    void StepUp() override { TMLgenericDevice::StepUp(); }

    /// <summary>VMT +0x7c, 0x41d6454: calls the inherited method only.</summary>
    void StepDown() override { TMLgenericDevice::StepDown(); }
};

/// <summary>Original: TMLatapeDevice (method table 0x41d5680), constructor 0x41d646c.</summary>
class MLSRV_CPP_API TMLatapeDevice final : public TMLgenericDevice
{
public:
    TMLatapeDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>VMT +0x68, 0x41d64e8: calls the inherited method only.</summary>
    void Play() override { TMLgenericDevice::Play(); }

    /// <summary>VMT +0x6c, 0x41d64f0: calls the inherited method only.</summary>
    void Stop() override { TMLgenericDevice::Stop(); }

    /// <summary>VMT +0x70, 0x41d6510: calls the inherited method only.</summary>
    void Wind() override { TMLgenericDevice::Wind(); }

    /// <summary>VMT +0x74, 0x41d6508: calls the inherited method only.</summary>
    void Rewind() override { TMLgenericDevice::Rewind(); }

    /// <summary>VMT +0x78, 0x41d64f8: calls the inherited method only.</summary>
    void StepUp() override { TMLgenericDevice::StepUp(); }

    /// <summary>VMT +0x7c, 0x41d6500: calls the inherited method only.</summary>
    void StepDown() override { TMLgenericDevice::StepDown(); }
};

/// <summary>Original: TMLtvDevice (method table 0x41d57b0), constructor 0x41d6518.</summary>
class MLSRV_CPP_API TMLtvDevice final : public TMLgenericDevice
{
public:
    TMLtvDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>VMT +0x78, 0x41d6590: calls the inherited method only.</summary>
    void StepUp() override { TMLgenericDevice::StepUp(); }

    /// <summary>VMT +0x7c, 0x41d6598: calls the inherited method only.</summary>
    void StepDown() override { TMLgenericDevice::StepDown(); }
};

/// <summary>Original: TMLvtapeDevice (method table 0x41d58d8), constructor 0x41d65a0.</summary>
class MLSRV_CPP_API TMLvtapeDevice final : public TMLgenericDevice
{
public:
    TMLvtapeDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>VMT +0x68, 0x41d661c: calls the inherited method only.</summary>
    void Play() override { TMLgenericDevice::Play(); }

    /// <summary>VMT +0x6c, 0x41d6624: calls the inherited method only.</summary>
    void Stop() override { TMLgenericDevice::Stop(); }

    /// <summary>VMT +0x70, 0x41d6644: calls the inherited method only.</summary>
    void Wind() override { TMLgenericDevice::Wind(); }

    /// <summary>VMT +0x74, 0x41d663c: calls the inherited method only.</summary>
    void Rewind() override { TMLgenericDevice::Rewind(); }

    /// <summary>VMT +0x78, 0x41d662c: calls the inherited method only.</summary>
    void StepUp() override { TMLgenericDevice::StepUp(); }

    /// <summary>VMT +0x7c, 0x41d6634: calls the inherited method only.</summary>
    void StepDown() override { TMLgenericDevice::StepDown(); }
};

/// <summary>Original: TMLvtape2Device (method table 0x41d5a08), constructor 0x41d664c; IR bytes 0/2 = 1/1.</summary>
class MLSRV_CPP_API TMLvtape2Device final : public TMLgenericDevice
{
public:
    TMLvtape2Device(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>VMT +0x68, 0x41d66c8: calls the inherited method only.</summary>
    void Play() override { TMLgenericDevice::Play(); }

    /// <summary>VMT +0x6c, 0x41d66d0: calls the inherited method only.</summary>
    void Stop() override { TMLgenericDevice::Stop(); }

    /// <summary>VMT +0x70, 0x41d66f0: calls the inherited method only.</summary>
    void Wind() override { TMLgenericDevice::Wind(); }

    /// <summary>VMT +0x74, 0x41d66e8: calls the inherited method only.</summary>
    void Rewind() override { TMLgenericDevice::Rewind(); }

    /// <summary>VMT +0x78, 0x41d66d8: calls the inherited method only.</summary>
    void StepUp() override { TMLgenericDevice::StepUp(); }

    /// <summary>VMT +0x7c, 0x41d66e0: calls the inherited method only.</summary>
    void StepDown() override { TMLgenericDevice::StepDown(); }
};

/// <summary>Original: TMLvauxDevice (method table 0x41d5b38), constructor 0x41d66f8.</summary>
class MLSRV_CPP_API TMLvauxDevice final : public TMLgenericDevice
{
public:
    TMLvauxDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>VMT +0x68, 0x41d6784: calls the inherited method only.</summary>
    void Play() override { TMLgenericDevice::Play(); }

    /// <summary>VMT +0x6c, 0x41d678c: calls the inherited method only.</summary>
    void Stop() override { TMLgenericDevice::Stop(); }

    /// <summary>VMT +0x70, 0x41d679c: calls the inherited method only.</summary>
    void Wind() override { TMLgenericDevice::Wind(); }

    /// <summary>VMT +0x74, 0x41d6794: calls the inherited method only.</summary>
    void Rewind() override { TMLgenericDevice::Rewind(); }

    /// <summary>VMT +0x78, 0x41d6774: calls the inherited method only.</summary>
    void StepUp() override { TMLgenericDevice::StepUp(); }

    /// <summary>VMT +0x7c, 0x41d677c: calls the inherited method only.</summary>
    void StepDown() override { TMLgenericDevice::StepDown(); }
};

/// <summary>Original: TMLsatDevice (method table 0x41d5c64), constructor 0x41d67a4; remembers the IR selection with Type12 2 (+0x6d).</summary>
class MLSRV_CPP_API TMLsatDevice final : public TMLgenericDevice
{
public:
    TMLsatDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>VMT +0x78, 0x41d681c: calls the inherited method only.</summary>
    void StepUp() override { TMLgenericDevice::StepUp(); }

    /// <summary>VMT +0x7c, 0x41d6824: calls the inherited method only.</summary>
    void StepDown() override { TMLgenericDevice::StepDown(); }
};

/// <summary>Original: TMLnradioDevice (method table 0x41d5d90), constructor 0x41d682c.</summary>
class MLSRV_CPP_API TMLnradioDevice final : public TMLgenericDevice
{
public:
    TMLnradioDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>VMT +0x68, 0x41d68a8: calls the inherited method only.</summary>
    void Play() override { TMLgenericDevice::Play(); }

    /// <summary>VMT +0x6c, 0x41d68b0: calls the inherited method only.</summary>
    void Stop() override { TMLgenericDevice::Stop(); }

    /// <summary>VMT +0x70, 0x41d68d0: calls the inherited method only.</summary>
    void Wind() override { TMLgenericDevice::Wind(); }

    /// <summary>VMT +0x74, 0x41d68c8: calls the inherited method only.</summary>
    void Rewind() override { TMLgenericDevice::Rewind(); }

    /// <summary>VMT +0x78, 0x41d68b8: calls the inherited method only.</summary>
    void StepUp() override { TMLgenericDevice::StepUp(); }

    /// <summary>VMT +0x7c, 0x41d68c0: calls the inherited method only.</summary>
    void StepDown() override { TMLgenericDevice::StepDown(); }
};

/// <summary>Original: TMLnmusicDevice (method table 0x41d5ec0), constructor 0x41d68d8.</summary>
class MLSRV_CPP_API TMLnmusicDevice final : public TMLgenericDevice
{
public:
    TMLnmusicDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>VMT +0x68, 0x41d6954: calls the inherited method only.</summary>
    void Play() override { TMLgenericDevice::Play(); }

    /// <summary>VMT +0x6c, 0x41d695c: calls the inherited method only.</summary>
    void Stop() override { TMLgenericDevice::Stop(); }

    /// <summary>VMT +0x70, 0x41d697c: calls the inherited method only.</summary>
    void Wind() override { TMLgenericDevice::Wind(); }

    /// <summary>VMT +0x74, 0x41d6974: calls the inherited method only.</summary>
    void Rewind() override { TMLgenericDevice::Rewind(); }

    /// <summary>VMT +0x78, 0x41d6964: calls the inherited method only.</summary>
    void StepUp() override { TMLgenericDevice::StepUp(); }

    /// <summary>VMT +0x7c, 0x41d696c: calls the inherited method only.</summary>
    void StepDown() override { TMLgenericDevice::StepDown(); }
};

/// <summary>Original: TMLdvdDevice (method table 0x41d5ff0), constructor 0x41d6984.</summary>
class MLSRV_CPP_API TMLdvdDevice final : public TMLgenericDevice
{
public:
    TMLdvdDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>VMT +0x68, 0x41d69fc: calls the inherited method only.</summary>
    void Play() override { TMLgenericDevice::Play(); }

    /// <summary>VMT +0x6c, 0x41d6a04: calls the inherited method only.</summary>
    void Stop() override { TMLgenericDevice::Stop(); }

    /// <summary>VMT +0x70, 0x41d6a24: calls the inherited method only.</summary>
    void Wind() override { TMLgenericDevice::Wind(); }

    /// <summary>VMT +0x74, 0x41d6a1c: calls the inherited method only.</summary>
    void Rewind() override { TMLgenericDevice::Rewind(); }

    /// <summary>VMT +0x78, 0x41d6a0c: calls the inherited method only.</summary>
    void StepUp() override { TMLgenericDevice::StepUp(); }

    /// <summary>VMT +0x7c, 0x41d6a14: calls the inherited method only.</summary>
    void StepDown() override { TMLgenericDevice::StepDown(); }
};

/// <summary>Original: TMLaauxDevice (method table 0x41d611c), constructor 0x41d6a2c.</summary>
class MLSRV_CPP_API TMLaauxDevice final : public TMLgenericDevice
{
public:
    TMLaauxDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>VMT +0x68, 0x41d6aa8: calls the inherited method only.</summary>
    void Play() override { TMLgenericDevice::Play(); }

    /// <summary>VMT +0x6c, 0x41d6ab0: calls the inherited method only.</summary>
    void Stop() override { TMLgenericDevice::Stop(); }

    /// <summary>VMT +0x70, 0x41d6ad0: calls the inherited method only.</summary>
    void Wind() override { TMLgenericDevice::Wind(); }

    /// <summary>VMT +0x74, 0x41d6ac8: calls the inherited method only.</summary>
    void Rewind() override { TMLgenericDevice::Rewind(); }

    /// <summary>VMT +0x78, 0x41d6ab8: calls the inherited method only.</summary>
    void StepUp() override { TMLgenericDevice::StepUp(); }

    /// <summary>VMT +0x7c, 0x41d6ac0: calls the inherited method only.</summary>
    void StepDown() override { TMLgenericDevice::StepDown(); }
};

/// <summary>Original: TMLdoorCameraDevice (method table 0x41d6248), constructor 0x41d6ad8.</summary>
class MLSRV_CPP_API TMLdoorCameraDevice final : public TMLgenericDevice
{
public:
    TMLdoorCameraDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>VMT +0x78, 0x41d6b58: calls the inherited method only.</summary>
    void StepUp() override { TMLgenericDevice::StepUp(); }

    /// <summary>VMT +0x7c, 0x41d6b60: calls the inherited method only.</summary>
    void StepDown() override { TMLgenericDevice::StepDown(); }
};

} // namespace mlsrv
