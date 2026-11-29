/*
 * The MySensors Arduino library handles the wireless radio link and protocol
 * between your home built sensors/actuators and HA controller of choice.
 * The sensors forms a self healing radio network with optional repeaters. Each
 * repeater and gateway builds a routing tables in EEPROM which keeps track of the
 * network topology allowing messages to be routed to nodes.
 *
 * Created by Henrik Ekblad <henrik.ekblad@mysensors.org>
 * Copyright (C) 2013-2026 Sensnology AB
 * Full contributor list: https://github.com/mysensors/MySensors/graphs/contributors
 *
 * Documentation: http://www.mysensors.org
 * Support Forum: http://forum.mysensors.org
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * version 2 as published by the Free Software Foundation.
 */

#include "MyConfig.h"
#include "MyTransport.h"
#include "MyProtocol.h"
#include "MyHelperFunctions.h"
#include <string.h>
#include <ctype.h>

char _fmtBuffer[MY_GATEWAY_MAX_SEND_LENGTH];
char _convBuffer[MAX_PAYLOAD_SIZE * 2 + 1];

// Decode a hex string into a binary buffer. Decoding stops at the first non-hex character,
// at the end of the input (len characters or null terminator) or when the buffer is full.
// Returns the number of decoded bytes.
static uint8_t protocolH2B(const char *hex, size_t len, uint8_t *buffer, const uint8_t bufferSize)
{
	uint8_t blen = 0;
	while (len >= 2u && blen < bufferSize && isxdigit((unsigned char)hex[0]) &&
	        isxdigit((unsigned char)hex[1])) {
		buffer[blen++] = (uint8_t)((convertH2I(hex[0]) << 4) | convertH2I(hex[1]));
		hex += 2;
		len -= 2u;
	}
	return blen;
}

bool protocolSerial2MyMessage(MyMessage &message, char *inputString)
{
	char *str, *p;
	uint8_t index = 0;
	mysensors_command_t command = C_INVALID_7;
	message.setSender(GATEWAY_ADDRESS);
	message.setLast(GATEWAY_ADDRESS);
	message.setEcho(false);

	// Extract command data coming on serial line
	for (str = strtok_r(inputString, ";", &p); // split using semicolon
	        str && index < 5; // loop while str is not null an max 4 times
	        str = strtok_r(NULL, ";", &p), index++ // get subsequent tokens
	    ) {
		switch (index) {
		case 0: // Radio id (destination)
			message.setDestination(atoi(str));
			break;
		case 1: // Child id
			message.setSensor(atoi(str));
			break;
		case 2: // Message type
			command = static_cast<mysensors_command_t>(atoi(str));
			message.setCommand(command);
			break;
		case 3: // Should we request echo from destination?
			message.setRequestEcho(atoi(str) ? 1 : 0);
			break;
		case 4: // Data type
			message.setType(atoi(str));
			break;
		}
	}
	// payload
	if (str == NULL) {
		// no payload, set default value
		message.set((uint8_t)0);
	} else if (command == C_STREAM) {
		// stream payload
		uint8_t bvalue[MAX_PAYLOAD_SIZE];
		const uint8_t blen = protocolH2B(str, strlen(str), bvalue, sizeof(bvalue));
		message.set(bvalue, blen);
	} else {
		// regular payload
		char *value = str;
		// Remove trailing carriage return and newline character (if it exists)
		const size_t valueLength = strlen(value);
		if (valueLength > 0u && (value[valueLength - 1u] == '\r' || value[valueLength - 1u] == '\n')) {
			value[valueLength - 1u] = '\0';
		}
		message.set(value);
	}
	return (index == 5);
}

char *protocolMyMessage2Serial(const MyMessage &message)
{
	(void)snprintf_P(_fmtBuffer, (uint8_t)MY_GATEWAY_MAX_SEND_LENGTH,
	                 PSTR("%" PRIu8 ";%" PRIu8 ";%" PRIu8 ";%" PRIu8 ";%" PRIu8 ";%s\n"), message.getSender(),
	                 message.getSensor(), message.getCommand(), message.isEcho(), message.getType(),
	                 message.getString(_convBuffer));
	return _fmtBuffer;
}

char *protocolMyMessage2MQTT(const char *prefix, const MyMessage &message)
{
	(void)snprintf_P(_fmtBuffer, (uint8_t)MY_GATEWAY_MAX_SEND_LENGTH,
	                 PSTR("%s/%" PRIu8 "/%" PRIu8 "/%" PRIu8 "/%" PRIu8 "/%" PRIu8 ""), prefix,
	                 message.getSender(), message.getSensor(), message.getCommand(), message.isEcho(),
	                 message.getType());
	return _fmtBuffer;
}


bool protocolMQTT2MyMessage(MyMessage &message, char *topic, uint8_t *payload,
                            const unsigned int length)
{
	char *str, *p;
	uint8_t index = 0;
	message.setSender(GATEWAY_ADDRESS);
	message.setLast(GATEWAY_ADDRESS);
	message.setEcho(false);
	// topic must start with "<MY_MQTT_SUBSCRIBE_TOPIC_PREFIX>/"
	const size_t prefixLength = strlen(MY_MQTT_SUBSCRIBE_TOPIC_PREFIX);
	if (topic == NULL || strncmp(topic, MY_MQTT_SUBSCRIBE_TOPIC_PREFIX, prefixLength) != 0 ||
	        topic[prefixLength] != '/') {
		return false;
	}
	for (str = strtok_r(topic + prefixLength + 1, "/", &p);
	        str && index < 5;
	        str = strtok_r(NULL, "/", &p), index++
	    ) {
		switch (index) {
		case 0:
			// Node id
			message.setDestination(atoi(str));
			break;
		case 1:
			// Sensor id
			message.setSensor(atoi(str));
			break;
		case 2: {
			// Command type
			const mysensors_command_t command = static_cast<mysensors_command_t>(atoi(str));
			message.setCommand(command);
			// Add payload
			if (command == C_STREAM) {
				// payload is not null terminated, use length
				uint8_t bvalue[MAX_PAYLOAD_SIZE];
				const uint8_t blen = protocolH2B((const char *)payload, length, bvalue, sizeof(bvalue));
				message.set(bvalue, blen);
			} else {
				// terminate string
				char value[MAX_PAYLOAD_SIZE + 1];
				const uint8_t payloadLen = (uint8_t)min((unsigned int)MAX_PAYLOAD_SIZE, length);
				(void)memcpy(value, payload, payloadLen);
				value[payloadLen] = '\0';
				message.set(value);
			}
			break;
		}
		case 3:
			// Echo flag
			message.setRequestEcho(atoi(str) ? 1 : 0);
			break;
		case 4:
			// Sub type
			message.setType(atoi(str));
			break;
		}
	}
	// Return true if input valid
	return (index == 5);
}
