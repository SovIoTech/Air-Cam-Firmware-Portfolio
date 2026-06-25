#!/usr/bin/env python3
import time
import hmac
import hashlib
import base64
import urllib.parse

print("=== Azure SAS Token Generator for REST API ===")

# --- INPUT DATA ---
hub_name = "YOUR-IOT-HUB"
device_id = "AirCam"
# paste the 'SharedAccessKey' part of your connection string here:
device_key = "YOUR_AZURE_DEVICE_SAS_KEY_BASE64"

# 1. Create the resource uri (MUST be lowercase for the REST API)
resource_uri = f"{hub_name}.azure-devices.net/devices/{device_id}".lower()

# 2. Set expiry (1 year from now)
ttl = int(time.time()) + (3600 * 24 * 365)

# 3. Create the signature string
# Azure expects: urlencoded_uri + \n + expiry
encoded_uri = urllib.parse.quote(resource_uri, safe='')
string_to_sign = f"{encoded_uri}\n{ttl}"

# 4. Sign with hmac-sha256
try:
    # Decode the base64 key
    decoded_key = base64.b64decode(device_key)

    # Sign the string
    signature_bytes = hmac.new(decoded_key,
                               string_to_sign.encode('utf-8'),
                               hashlib.sha256).digest()

    # Base64 encode the result and url-encode it for the final token
    signature_base64 = base64.b64encode(signature_bytes).decode('utf-8')
    encoded_signature = urllib.parse.quote(signature_base64)

    # 5. Construct final token
    token = f"SharedAccessSignature sr={encoded_uri}&sig={encoded_signature}&se={ttl}"

    print("\n--- Verified Config Strings ---")
    print(f"URL: https://{hub_name}.azure-devices.net/devices/{device_id}/messages/events?api-version=2018-06-30")
    print("\n--- Copy this full token for Postman/ESP32 ---")
    print(token)
    print("-------------------------------------------\n")

except Exception as e:
    print(f"Error: {e}")
