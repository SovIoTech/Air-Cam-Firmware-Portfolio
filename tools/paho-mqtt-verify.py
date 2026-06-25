import paho.mqtt.client as mqtt

BROKER_IP = "127.0.0.1"
TOPIC = "A7670Pub"

def on_message(client, userdata, msg):
    with open("captured_image.jpg", "wb") as f:
        f.write(msg.payload)
    print(f"Success! Image saved ({len(msg.payload)} bytes)")

client = mqtt.Client()
client.on_message = on_message
client.connect(BROKER_IP, 1883)
client.subscribe(TOPIC)
print("Broker is live. Waiting for ESP32 image...")
client.loop_forever()
