#include "hal/transport/CC1101/driver/CC1101.h"

bool transportInit(void)
{
	const bool result = CC1101_initialise();
#if !defined(MY_GATEWAY_FEATURE) && !defined(MY_CC1101_ATC_MODE_DISABLED)
	CC1101_setATC(true, CC1101_TARGET_RSSI);
#endif
	return result;
}

void transportSetAddress(const uint8_t address)
{
	CC1101_setAddress(address);
}

uint8_t transportGetAddress(void)
{
	return CC1101_getAddress();
}

bool transportSend(const uint8_t to, const void *data, const uint8_t len, const bool noACK)
{
	return CC1101_sendWithRetry(to, data, len, noACK);
}

bool transportDataAvailable(void)
{
	CC1101_handle();
	return CC1101_packetAvailable();
}

bool transportSanityCheck(void)
{
	return CC1101_sanityCheck();
}

uint8_t transportReceive(void *data)
{
	return CC1101_getData(static_cast<uint8_t *>(data), MAX_MESSAGE_SIZE);
}

void transportSleep(void)
{
	CC1101_sleep();
}

void transportStandBy(void)
{
	CC1101_wakeUp();
}

void transportPowerDown(void)
{
	// No power control.
}

void transportPowerUp(void)
{
	// No power control.
}

int16_t transportGetSendingRSSI(void)
{
	return CC1101_getSendingRSSI();
}

int16_t transportGetReceivingRSSI(void)
{
	return CC1101_getReceivingRSSI();
}

int16_t transportGetSendingSNR(void)
{
	return INVALID_SNR;
}

int16_t transportGetReceivingSNR(void)
{
	return INVALID_SNR;
}

int16_t transportGetTxPowerPercent(void)
{
	return static_cast<int16_t>(CC1101_getTxPowerPercent());
}

int16_t transportGetTxPowerLevel(void)
{
	return static_cast<int16_t>(CC1101_getTxPowerLevel());
}

bool transportSetTxPowerPercent(const uint8_t powerPercent)
{
	return CC1101_setTxPowerPercent(powerPercent);
}
