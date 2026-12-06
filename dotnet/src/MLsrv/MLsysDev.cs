namespace MLsrv;

// Original: unit MLsysDev – the 13 device classes (parent TMLgenericDevice, size 0xD8; the unit does not use the 4
// extra bytes). Each constructor (VMT +0x80) calls the inherited Create (0x41d6e28) and then sets source (+0x54),
// IR link byte (+0x55), Beo4 key (+0x56), IR bytes 0/2 (+0x57/+0x58), audio (+0x59), +0x5a = 1 and the name (+0x50).
// The overridden key slots (+0x68…+0x7c) only call the inherited method (call 0x41d80ec… ; ret), as in the original.
// Meaning of the Beo4 codes (0x80 TV, 0x81 Radio, 0x92 CD …) per the usual Beo4 key assignment (Assumption).

/// <summary>Original: TMLradioDevice (method table 0x41d5428), constructor 0x41d6334.</summary>
public sealed class TMLradioDevice : TMLgenericDevice
{
    public TMLradioDevice(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = MlSource.ATuner1;
        IrLink = 1;
        Beo4Key = (byte)MLsrv.Beo4Key.Radio;
        Audio = true;
        AcceptsNumber = true;
        FriendlyName = "A.TUNER";
    }

    /// <summary>VMT +0x78, 0x41d63b0: calls the inherited method only.</summary>
    public override void StepUp() => base.StepUp();

    /// <summary>VMT +0x7c, 0x41d63b8: calls the inherited method only.</summary>
    public override void StepDown() => base.StepDown();
}

/// <summary>Original: TMLcdDevice (method table 0x41d5558), constructor 0x41d63c0.</summary>
public sealed class TMLcdDevice : TMLgenericDevice
{
    public TMLcdDevice(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = MlSource.ACd1;
        IrLink = 1;
        Beo4Key = (byte)MLsrv.Beo4Key.Cd;
        Audio = true;
        AcceptsNumber = true;
        FriendlyName = "A.CD";
    }

    /// <summary>VMT +0x68, 0x41d643c: calls the inherited method only.</summary>
    public override void Play() => base.Play();

    /// <summary>VMT +0x6c, 0x41d6444: calls the inherited method only.</summary>
    public override void Stop() => base.Stop();

    /// <summary>VMT +0x70, 0x41d6464: calls the inherited method only.</summary>
    public override void Wind() => base.Wind();

    /// <summary>VMT +0x74, 0x41d645c: calls the inherited method only.</summary>
    public override void Rewind() => base.Rewind();

    /// <summary>VMT +0x78, 0x41d644c: calls the inherited method only.</summary>
    public override void StepUp() => base.StepUp();

    /// <summary>VMT +0x7c, 0x41d6454: calls the inherited method only.</summary>
    public override void StepDown() => base.StepDown();
}

/// <summary>Original: TMLatapeDevice (method table 0x41d5680), constructor 0x41d646c.</summary>
public sealed class TMLatapeDevice : TMLgenericDevice
{
    public TMLatapeDevice(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = MlSource.ATape1;
        IrLink = 1;
        Beo4Key = (byte)MLsrv.Beo4Key.ATape;
        Audio = true;
        AcceptsNumber = true;
        FriendlyName = "A.TAPE";
    }

    /// <summary>VMT +0x68, 0x41d64e8: calls the inherited method only.</summary>
    public override void Play() => base.Play();

    /// <summary>VMT +0x6c, 0x41d64f0: calls the inherited method only.</summary>
    public override void Stop() => base.Stop();

    /// <summary>VMT +0x70, 0x41d6510: calls the inherited method only.</summary>
    public override void Wind() => base.Wind();

    /// <summary>VMT +0x74, 0x41d6508: calls the inherited method only.</summary>
    public override void Rewind() => base.Rewind();

    /// <summary>VMT +0x78, 0x41d64f8: calls the inherited method only.</summary>
    public override void StepUp() => base.StepUp();

    /// <summary>VMT +0x7c, 0x41d6500: calls the inherited method only.</summary>
    public override void StepDown() => base.StepDown();
}

/// <summary>Original: TMLtvDevice (method table 0x41d57b0), constructor 0x41d6518.</summary>
public sealed class TMLtvDevice : TMLgenericDevice
{
    public TMLtvDevice(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = MlSource.VTuner1;
        IrLink = 0;
        Beo4Key = (byte)MLsrv.Beo4Key.Tv;
        Audio = false;
        AcceptsNumber = true;
        FriendlyName = "TV";
    }

    /// <summary>VMT +0x78, 0x41d6590: calls the inherited method only.</summary>
    public override void StepUp() => base.StepUp();

    /// <summary>VMT +0x7c, 0x41d6598: calls the inherited method only.</summary>
    public override void StepDown() => base.StepDown();
}

/// <summary>Original: TMLvtapeDevice (method table 0x41d58d8), constructor 0x41d65a0.</summary>
public sealed class TMLvtapeDevice : TMLgenericDevice
{
    public TMLvtapeDevice(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = MlSource.VTape1;
        IrLink = 5;
        Beo4Key = (byte)MLsrv.Beo4Key.VTape;
        Audio = false;
        AcceptsNumber = true;
        FriendlyName = "V.TAPE";
    }

    /// <summary>VMT +0x68, 0x41d661c: calls the inherited method only.</summary>
    public override void Play() => base.Play();

    /// <summary>VMT +0x6c, 0x41d6624: calls the inherited method only.</summary>
    public override void Stop() => base.Stop();

    /// <summary>VMT +0x70, 0x41d6644: calls the inherited method only.</summary>
    public override void Wind() => base.Wind();

    /// <summary>VMT +0x74, 0x41d663c: calls the inherited method only.</summary>
    public override void Rewind() => base.Rewind();

    /// <summary>VMT +0x78, 0x41d662c: calls the inherited method only.</summary>
    public override void StepUp() => base.StepUp();

    /// <summary>VMT +0x7c, 0x41d6634: calls the inherited method only.</summary>
    public override void StepDown() => base.StepDown();
}

/// <summary>Original: TMLvtape2Device (method table 0x41d5a08), constructor 0x41d664c; IR bytes 0/2 = 1/1.</summary>
public sealed class TMLvtape2Device : TMLgenericDevice
{
    public TMLvtape2Device(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = MlSource.VTape2;
        IrLink = 5;
        Beo4Key = (byte)MLsrv.Beo4Key.VTape;
        IrByte0 = 1;
        IrByte2 = 1;
        Audio = false;
        AcceptsNumber = true;
        FriendlyName = "V.DVD";
    }

    /// <summary>VMT +0x68, 0x41d66c8: calls the inherited method only.</summary>
    public override void Play() => base.Play();

    /// <summary>VMT +0x6c, 0x41d66d0: calls the inherited method only.</summary>
    public override void Stop() => base.Stop();

    /// <summary>VMT +0x70, 0x41d66f0: calls the inherited method only.</summary>
    public override void Wind() => base.Wind();

    /// <summary>VMT +0x74, 0x41d66e8: calls the inherited method only.</summary>
    public override void Rewind() => base.Rewind();

    /// <summary>VMT +0x78, 0x41d66d8: calls the inherited method only.</summary>
    public override void StepUp() => base.StepUp();

    /// <summary>VMT +0x7c, 0x41d66e0: calls the inherited method only.</summary>
    public override void StepDown() => base.StepDown();
}

/// <summary>Original: TMLvauxDevice (method table 0x41d5b38), constructor 0x41d66f8.</summary>
public sealed class TMLvauxDevice : TMLgenericDevice
{
    public TMLvauxDevice(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = MlSource.VAux1;
        IrLink = 0;
        Beo4Key = (byte)MLsrv.Beo4Key.VAux;
        Audio = false;
        AcceptsNumber = true;
        FriendlyName = "V.AUX";
    }

    /// <summary>VMT +0x68, 0x41d6784: calls the inherited method only.</summary>
    public override void Play() => base.Play();

    /// <summary>VMT +0x6c, 0x41d678c: calls the inherited method only.</summary>
    public override void Stop() => base.Stop();

    /// <summary>VMT +0x70, 0x41d679c: calls the inherited method only.</summary>
    public override void Wind() => base.Wind();

    /// <summary>VMT +0x74, 0x41d6794: calls the inherited method only.</summary>
    public override void Rewind() => base.Rewind();

    /// <summary>VMT +0x78, 0x41d6774: calls the inherited method only.</summary>
    public override void StepUp() => base.StepUp();

    /// <summary>VMT +0x7c, 0x41d677c: calls the inherited method only.</summary>
    public override void StepDown() => base.StepDown();
}

/// <summary>Original: TMLsatDevice (method table 0x41d5c64), constructor 0x41d67a4; remembers the IR selection with Type12 2 (+0x6d).</summary>
public sealed class TMLsatDevice : TMLgenericDevice
{
    public TMLsatDevice(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = MlSource.VSat1;
        IrLink = 0;
        Beo4Key = (byte)MLsrv.Beo4Key.Sat;
        Audio = false;
        AcceptsNumber = true;
        RememberIrType2 = true;
        FriendlyName = "SAT";
    }

    /// <summary>VMT +0x78, 0x41d681c: calls the inherited method only.</summary>
    public override void StepUp() => base.StepUp();

    /// <summary>VMT +0x7c, 0x41d6824: calls the inherited method only.</summary>
    public override void StepDown() => base.StepDown();
}

/// <summary>Original: TMLnradioDevice (method table 0x41d5d90), constructor 0x41d682c.</summary>
public sealed class TMLnradioDevice : TMLgenericDevice
{
    public TMLnradioDevice(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = MlSource.NRadio;
        IrLink = 1;
        Beo4Key = (byte)MLsrv.Beo4Key.NRadio;
        Audio = true;
        AcceptsNumber = true;
        FriendlyName = "N.RADIO";
    }

    /// <summary>VMT +0x68, 0x41d68a8: calls the inherited method only.</summary>
    public override void Play() => base.Play();

    /// <summary>VMT +0x6c, 0x41d68b0: calls the inherited method only.</summary>
    public override void Stop() => base.Stop();

    /// <summary>VMT +0x70, 0x41d68d0: calls the inherited method only.</summary>
    public override void Wind() => base.Wind();

    /// <summary>VMT +0x74, 0x41d68c8: calls the inherited method only.</summary>
    public override void Rewind() => base.Rewind();

    /// <summary>VMT +0x78, 0x41d68b8: calls the inherited method only.</summary>
    public override void StepUp() => base.StepUp();

    /// <summary>VMT +0x7c, 0x41d68c0: calls the inherited method only.</summary>
    public override void StepDown() => base.StepDown();
}

/// <summary>Original: TMLnmusicDevice (method table 0x41d5ec0), constructor 0x41d68d8.</summary>
public sealed class TMLnmusicDevice : TMLgenericDevice
{
    public TMLnmusicDevice(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = MlSource.NMusic;
        IrLink = 1;
        Beo4Key = (byte)MLsrv.Beo4Key.NMusic;
        Audio = true;
        AcceptsNumber = true;
        FriendlyName = "N.MUSIC";
    }

    /// <summary>VMT +0x68, 0x41d6954: calls the inherited method only.</summary>
    public override void Play() => base.Play();

    /// <summary>VMT +0x6c, 0x41d695c: calls the inherited method only.</summary>
    public override void Stop() => base.Stop();

    /// <summary>VMT +0x70, 0x41d697c: calls the inherited method only.</summary>
    public override void Wind() => base.Wind();

    /// <summary>VMT +0x74, 0x41d6974: calls the inherited method only.</summary>
    public override void Rewind() => base.Rewind();

    /// <summary>VMT +0x78, 0x41d6964: calls the inherited method only.</summary>
    public override void StepUp() => base.StepUp();

    /// <summary>VMT +0x7c, 0x41d696c: calls the inherited method only.</summary>
    public override void StepDown() => base.StepDown();
}

/// <summary>Original: TMLdvdDevice (method table 0x41d5ff0), constructor 0x41d6984.</summary>
public sealed class TMLdvdDevice : TMLgenericDevice
{
    public TMLdvdDevice(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = MlSource.VCd1;
        IrLink = 0;
        Beo4Key = (byte)MLsrv.Beo4Key.Dvd;
        Audio = false;
        AcceptsNumber = true;
        FriendlyName = "DVD";
    }

    /// <summary>VMT +0x68, 0x41d69fc: calls the inherited method only.</summary>
    public override void Play() => base.Play();

    /// <summary>VMT +0x6c, 0x41d6a04: calls the inherited method only.</summary>
    public override void Stop() => base.Stop();

    /// <summary>VMT +0x70, 0x41d6a24: calls the inherited method only.</summary>
    public override void Wind() => base.Wind();

    /// <summary>VMT +0x74, 0x41d6a1c: calls the inherited method only.</summary>
    public override void Rewind() => base.Rewind();

    /// <summary>VMT +0x78, 0x41d6a0c: calls the inherited method only.</summary>
    public override void StepUp() => base.StepUp();

    /// <summary>VMT +0x7c, 0x41d6a14: calls the inherited method only.</summary>
    public override void StepDown() => base.StepDown();
}

/// <summary>Original: TMLaauxDevice (method table 0x41d611c), constructor 0x41d6a2c.</summary>
public sealed class TMLaauxDevice : TMLgenericDevice
{
    public TMLaauxDevice(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = MlSource.AAux1;
        IrLink = 1;
        Beo4Key = (byte)MLsrv.Beo4Key.AAux;
        Audio = true;
        AcceptsNumber = true;
        FriendlyName = "A.AUX";
    }

    /// <summary>VMT +0x68, 0x41d6aa8: calls the inherited method only.</summary>
    public override void Play() => base.Play();

    /// <summary>VMT +0x6c, 0x41d6ab0: calls the inherited method only.</summary>
    public override void Stop() => base.Stop();

    /// <summary>VMT +0x70, 0x41d6ad0: calls the inherited method only.</summary>
    public override void Wind() => base.Wind();

    /// <summary>VMT +0x74, 0x41d6ac8: calls the inherited method only.</summary>
    public override void Rewind() => base.Rewind();

    /// <summary>VMT +0x78, 0x41d6ab8: calls the inherited method only.</summary>
    public override void StepUp() => base.StepUp();

    /// <summary>VMT +0x7c, 0x41d6ac0: calls the inherited method only.</summary>
    public override void StepDown() => base.StepDown();
}

/// <summary>Original: TMLdoorCameraDevice (method table 0x41d6248), constructor 0x41d6ad8.</summary>
public sealed class TMLdoorCameraDevice : TMLgenericDevice
{
    public TMLdoorCameraDevice(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = MlSource.VDoorCamera;
        IrLink = 0;
        Beo4Key = (byte)MLsrv.Beo4Key.DoorCam;
        Audio = false;
        AcceptsNumber = true;
        FriendlyName = "V.DOORCAM";
    }

    /// <summary>VMT +0x78, 0x41d6b58: calls the inherited method only.</summary>
    public override void StepUp() => base.StepUp();

    /// <summary>VMT +0x7c, 0x41d6b60: calls the inherited method only.</summary>
    public override void StepDown() => base.StepDown();
}
