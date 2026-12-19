// motor power
#define MOTORS_EN		18
#define FORCE_MAINT 21
// Motors
#define MOT1_EN          39  // MOT1_1 , Motor PWM
#define MOT1_PH          40  // MOT1_2 , Direction
#define MOT1_SLEEP       41  // MOT1_3 , sleep
#define MOT1_FAULT       42  // MOT1_4 , fault, set to input

#define MOT2_EN          4  // MOT2_1 , Motor PWM
#define MOT2_PH          5  // MOT2_2 , Direction
#define MOT2_SLEEP       6  // MOT2_3 , sleep
#define MOT2_FAULT       7  // MOT2_4 , fault, set to input

#define FORWARD	1
#define REVERSE	0

#define DebugPort Serial
#define DBPrint(x) if(DebugPort) DebugPort.print(x)
#define DBPrintln(x) if(DebugPort) DebugPort.println(x)
#define DBPrintHex(x) if(DebugPort) DebugPort.print(x, HEX)

int motorDir = REVERSE;

void setup() {

  // set pin directions
  pinMode(MOT1_FAULT, INPUT_PULLUP);
  pinMode(MOT2_FAULT, INPUT_PULLUP);

  pinMode(FORCE_MAINT, OUTPUT);
  pinMode(MOTORS_EN, OUTPUT);

	pinMode(MOT1_EN,     OUTPUT); // MOT1-1 , Motor PWM
	pinMode(MOT1_PH,     OUTPUT); // MOT1-2 , Direction
	pinMode(MOT1_SLEEP,  OUTPUT); // MOT1-3

	pinMode(MOT2_EN,     OUTPUT); // MOT2-1 , Motor PWM
	pinMode(MOT2_PH,     OUTPUT); // MOT2-2 , Direction
	pinMode(MOT2_SLEEP,  OUTPUT); // MOT2-3

  // not in maintenance mode
  digitalWrite(FORCE_MAINT, HIGH);

  // take controller out of sleep mode
  // and make sure IMODE and PMODE are properly sampled
  digitalWrite(MOT1_SLEEP, LOW);
  digitalWrite(MOT2_SLEEP, LOW);
  vTaskDelay(5/portTICK_PERIOD_MS); // 5ms
  digitalWrite(MOT1_SLEEP, HIGH);
  digitalWrite(MOT2_SLEEP, HIGH);

  // enable motor power
  digitalWrite(MOTORS_EN, HIGH);

  DebugPort.begin(115200);
}

void loop() {
  static TickType_t xDelay = 5000/portTICK_PERIOD_MS; // 5s

    // change motor direction
    if(motorDir == FORWARD) {
        DBPrintln("Closing");
        motorDir = REVERSE;
    }
    else {
        DBPrintln("Opening");
        motorDir = FORWARD;
    }
    digitalWrite(MOT1_PH, motorDir);
    digitalWrite(MOT2_PH, motorDir);
    digitalWrite(MOT1_EN, HIGH);
    digitalWrite(MOT2_EN, HIGH);

    DBPrintln("MOPT1 nFault : " + String(digitalRead(MOT1_FAULT)?"OK":"Fault !!!"));
    DBPrintln("MOPT2 nFault : " + String(digitalRead(MOT2_FAULT)?"OK":"Fault !!!"));
    vTaskDelay(xDelay); // 5s pause to give time to the actuator to move.
    taskYIELD();
}
