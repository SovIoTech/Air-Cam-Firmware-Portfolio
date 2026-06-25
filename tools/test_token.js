const crypto = require("crypto");

const hub_name = "YOUR-IOT-HUB";
const device_id = "AirCam";
const device_key = "YOUR_AZURE_DEVICE_SAS_KEY_BASE64";

function generateToken() {

  const resource_uri =
    `${hub_name}.azure-devices.net/devices/${device_id}`.toLowerCase();

  const expiry = Math.floor(Date.now() / 1000) + 3600 * 24 * 365;

  const encoded_uri = encodeURIComponent(resource_uri);
  const string_to_sign = encoded_uri + "\n" + expiry;

  const decoded_key = Buffer.from(device_key, "base64");
  const signature = crypto
    .createHmac("sha256", decoded_key)
    .update(string_to_sign)
    .digest("base64");

  const encoded_sig = encodeURIComponent(signature);

  const token = `SharedAccessSignature sr=${encoded_uri}&sig=${encoded_sig}&se=${expiry}`;

  console.log("--- DEBUG INFO ---");
  console.log("Encoded URI: ", encoded_uri);
  console.log("String to Sign:\n", string_to_sign);
  console.log("\n--- FINAL TOKEN ---");
  console.log(token);

  console.log("\n--- POSTMAN URL ---");
  console.log(
    `https://${hub_name}.azure-devices.net/devices/${device_id}/messages/events?api-version=2018-06-30`,
  );
}

generateToken();
