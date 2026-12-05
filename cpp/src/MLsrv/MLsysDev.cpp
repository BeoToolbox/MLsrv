// C++ port of MLsysDev.cs.
#include "MLsysDev.h"

namespace mlsrv {

TMLradioDevice::TMLradioDevice(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    FSource = MlSource::ATuner1;
    FIrLink = 1;
    FBeo4Key = u8(mlsrv::Beo4Key::Radio);
    FAudio = true;
    FAcceptsNumber = true;
    FriendlyName("A.TUNER");
}

TMLcdDevice::TMLcdDevice(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    FSource = MlSource::ACd1;
    FIrLink = 1;
    FBeo4Key = u8(mlsrv::Beo4Key::Cd);
    FAudio = true;
    FAcceptsNumber = true;
    FriendlyName("A.CD");
}

TMLatapeDevice::TMLatapeDevice(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    FSource = MlSource::ATape1;
    FIrLink = 1;
    FBeo4Key = u8(mlsrv::Beo4Key::ATape);
    FAudio = true;
    FAcceptsNumber = true;
    FriendlyName("A.TAPE");
}

TMLtvDevice::TMLtvDevice(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    FSource = MlSource::VTuner1;
    FIrLink = 0;
    FBeo4Key = u8(mlsrv::Beo4Key::Tv);
    FAudio = false;
    FAcceptsNumber = true;
    FriendlyName("TV");
}

TMLvtapeDevice::TMLvtapeDevice(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    FSource = MlSource::VTape1;
    FIrLink = 5;
    FBeo4Key = u8(mlsrv::Beo4Key::VTape);
    FAudio = false;
    FAcceptsNumber = true;
    FriendlyName("V.TAPE");
}

TMLvtape2Device::TMLvtape2Device(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    FSource = MlSource::VTape2;
    FIrLink = 5;
    FBeo4Key = u8(mlsrv::Beo4Key::VTape);
    FIrByte0 = 1;
    FIrByte2 = 1;
    FAudio = false;
    FAcceptsNumber = true;
    FriendlyName("V.DVD");
}

TMLvauxDevice::TMLvauxDevice(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    FSource = MlSource::VAux1;
    FIrLink = 0;
    FBeo4Key = u8(mlsrv::Beo4Key::VAux);
    FAudio = false;
    FAcceptsNumber = true;
    FriendlyName("V.AUX");
}

TMLsatDevice::TMLsatDevice(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    FSource = MlSource::VSat1;
    FIrLink = 0;
    FBeo4Key = u8(mlsrv::Beo4Key::Sat);
    FAudio = false;
    FAcceptsNumber = true;
    FRememberIrType2 = true;
    FriendlyName("SAT");
}

TMLnradioDevice::TMLnradioDevice(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    FSource = MlSource::NRadio;
    FIrLink = 1;
    FBeo4Key = u8(mlsrv::Beo4Key::NRadio);
    FAudio = true;
    FAcceptsNumber = true;
    FriendlyName("N.RADIO");
}

TMLnmusicDevice::TMLnmusicDevice(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    FSource = MlSource::NMusic;
    FIrLink = 1;
    FBeo4Key = u8(mlsrv::Beo4Key::NMusic);
    FAudio = true;
    FAcceptsNumber = true;
    FriendlyName("N.MUSIC");
}

TMLdvdDevice::TMLdvdDevice(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    FSource = MlSource::VCd1;
    FIrLink = 0;
    FBeo4Key = u8(mlsrv::Beo4Key::Dvd);
    FAudio = false;
    FAcceptsNumber = true;
    FriendlyName("DVD");
}

TMLaauxDevice::TMLaauxDevice(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    FSource = MlSource::AAux1;
    FIrLink = 1;
    FBeo4Key = u8(mlsrv::Beo4Key::AAux);
    FAudio = true;
    FAcceptsNumber = true;
    FriendlyName("A.AUX");
}

TMLdoorCameraDevice::TMLdoorCameraDevice(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    FSource = MlSource::VDoorCamera;
    FIrLink = 0;
    FBeo4Key = u8(mlsrv::Beo4Key::DoorCam);
    FAudio = false;
    FAcceptsNumber = true;
    FriendlyName("V.DOORCAM");
}

} // namespace mlsrv
