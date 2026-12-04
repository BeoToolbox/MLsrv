namespace MLsrv;

// Original: unit PCsysDev – the ten PC devices. Each class overrides only the constructor (VMT +0x5c), calls
// TPCgenericDevice.Create (0x41da478) and then sets its parameters: source +0x34, Beo4 address +0x35, key +0x36,
// +0x37/+0x38 = 0, IR always +0x39, name +0x3c, audio +0x41, text status +0x3a, AutoDeblank +0x3b, position +0x42.
// All classes have size 0xB0.

/// <summary>Original: TPCsoundDevice (method table 0x41dc2dc, constructor 0x41dccf8), "PC".</summary>
public sealed class TPCsoundDevice(TMLsystem system, TMLserverSettings registry)
    : TPCgenericDevice(system, registry, (byte)MlSource.VPc1, 0x00, 0x8B, true, "PC", false, false, true, false);

/// <summary>Original: TPCcdDevice (0x41dc3e8, constructor 0x41dcd78), "CD". With SystemConfiguration 4–8 TPCsources sets source 0x8E and key 0x7A.</summary>
public sealed class TPCcdDevice(TMLsystem system, TMLserverSettings registry)
    : TPCgenericDevice(system, registry, (byte)MlSource.ACd1, 0x01, (byte)Beo4Key.Cd, false, "CD", true, false, false, true);

/// <summary>Original: TPCtvDevice (0x41dc4ec, constructor 0x41dcdf8), "TV".</summary>
public sealed class TPCtvDevice(TMLsystem system, TMLserverSettings registry)
    : TPCgenericDevice(system, registry, (byte)MlSource.VTuner1, 0x00, (byte)Beo4Key.Tv, true, "TV", false, false, false, true);

/// <summary>Original: TPCmusicDevice (0x41dc5f0, constructor 0x41dce78), "N.MUSIC".</summary>
public sealed class TPCmusicDevice(TMLsystem system, TMLserverSettings registry)
    : TPCgenericDevice(system, registry, (byte)MlSource.NMusic, 0x01, (byte)Beo4Key.NMusic, true, "N.MUSIC", true, true, true, true);

/// <summary>Original: TPCnavigatorDevice (0x41dc6fc, constructor 0x41dcefc), "NAVIGATOR".</summary>
public sealed class TPCnavigatorDevice(TMLsystem system, TMLserverSettings registry)
    : TPCgenericDevice(system, registry, (byte)MlSource.VPc1, 0xFF, 0xFF, true, "NAVIGATOR", true, false, false, false);

/// <summary>Original: TPCPhotoDevice (0x41dc810, constructor 0x41dcf84), "PHOTO".</summary>
public sealed class TPCPhotoDevice(TMLsystem system, TMLserverSettings registry)
    : TPCgenericDevice(system, registry, (byte)MlSource.VCamera, 0xFF, 0xFF, true, "PHOTO", true, true, false, true);

/// <summary>Original: TPCWebDevice (0x41dc91c, constructor 0x41dd008); in the original also named "PHOTO".</summary>
public sealed class TPCWebDevice(TMLsystem system, TMLserverSettings registry)
    : TPCgenericDevice(system, registry, (byte)MlSource.VCamera, 0xFF, 0xFF, true, "PHOTO", true, true, false, true);

/// <summary>Original: TPCVideoDevice (0x41dca24, constructor 0x41dd08c); in the original also named "PHOTO".</summary>
public sealed class TPCVideoDevice(TMLsystem system, TMLserverSettings registry)
    : TPCgenericDevice(system, registry, (byte)MlSource.VCamera, 0xFF, 0xFF, true, "PHOTO", true, true, false, true);

/// <summary>Original: TPCradioDevice (0x41dcb30, constructor 0x41dd110), "N.RADIO".</summary>
public sealed class TPCradioDevice(TMLsystem system, TMLserverSettings registry)
    : TPCgenericDevice(system, registry, (byte)MlSource.NRadio, 0x01, (byte)Beo4Key.NRadio, true, "N.RADIO", true, true, true, true);

/// <summary>Original: TPCdvdDevice (0x41dcc3c, constructor 0x41dd194), "DVD".</summary>
public sealed class TPCdvdDevice(TMLsystem system, TMLserverSettings registry)
    : TPCgenericDevice(system, registry, (byte)MlSource.VCd1, 0x00, (byte)Beo4Key.Dvd, false, "DVD", false, false, false, true);
