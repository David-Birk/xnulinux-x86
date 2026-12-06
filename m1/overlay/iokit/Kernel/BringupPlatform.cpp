/*
 * BRING-UP ONLY (xnulinux): minimal built-in platform expert, standing in for the closed AppleACPIPlatformExpert
 * kext. Wins over IOPanicPlatform (score 0) via the personality added in KernelConfigTables.cpp.
 */
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOLib.h>

extern "C" void ml_set_max_cpus(unsigned int max_cpus);

class BringupPlatform : public IOPlatformExpert
{
	OSDeclareDefaultStructors(BringupPlatform);
public:
	virtual bool start(IOService * provider) APPLE_KEXT_OVERRIDE;
};

#define super IOPlatformExpert
OSDefineMetaClassAndStructors(BringupPlatform, IOPlatformExpert);

bool
BringupPlatform::start(IOService * provider)
{
	if (!super::start(provider)) {
		return false;
	}
	/* The ACPI platform kext normally reports the CPU count (via IOCPU); commpage init blocks in ml_wait_max_cpus() until then. */
	ml_set_max_cpus(1);
	registerService();
	/* bsd_init waits up to 30 s each for these; the real RTC/NVRAM kexts normally publish them */
	publishResource("IORTC", this);
	publishResource("IONVRAM", this);
	return true;
}
