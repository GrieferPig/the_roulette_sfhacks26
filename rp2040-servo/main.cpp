#include <Arduino.h>
#include <Servo.h>

Servo servo1;

void setup()
{
  Serial.begin(115200);
  servo1.attach(0);
  servo1.write(90); // Start at middle position
}

void loop()
{
  if (Serial.available() > 0)
  {
    int val = Serial.parseInt();

    if (val >= 0 && val <= 90)
    {
      servo1.write(val * 2);
      Serial.print("Moving servo to: ");
      Serial.println(val * 2);
    }
  }
}