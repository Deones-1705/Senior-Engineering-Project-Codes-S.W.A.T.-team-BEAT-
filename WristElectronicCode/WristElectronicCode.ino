/*
  Wrist Remote Code
  Author: Deones William Alfons
  Date: 12/23/2026
  Description: A simple interrupt wakes the uC up and it sends IR signal to BEAT
               to either turn motor to left or right. 
               It has a watchdog timer that counts to 24 seconds using 3x 8 seconds interrupts.
*/
#include <avr/sleep.h>
#include <avr/interrupt.h>
#include <avr/wdt.h>
#include <avr/delay.h>

#define PIN_IR_LED 1
#define PIN_INT_RIGHT 2
#define PIN_INT_LEFT 4

#define LEFT_COMMAND_MSK (1 << 1)
#define RIGHT_COMMAND_MSK (1 << 0)

const uint8_t FREQUENCY = 104; // 8,000,000/(2*1*38,000) = 104.26 --> 104, straight from datasheet
const uint8_t BITS = 8; // 8 bits in 1 byte

const uint8_t ADDRESS = 0x5F; // {0,1,0,1, 1,1,1,1} --> Box address

const uint8_t RIGHT_COMMAND_S = 0x3A; // {0,0,1,1, 1,0,1,0} --> Right small push
const uint8_t RIGHT_COMMAND_B = 0x3F; // {0,0,1,1, 1,1,1,1} --> Right big push

const uint8_t LEFT_COMMAND_S = 0xF3; // {1,1,1,1, 0,0,1,1} --> Left small push
const uint8_t LEFT_COMMAND_B = 0xF0; // {1,1,1,1, 0,0,0,0} --> Left big push

uint8_t STATE = 0x00; // {0,0,0,0, 0,0,0,0} --> using 2 last bit for boolean, Left command, Right command

volatile uint8_t wdtTicks = 0;

volatile bool btnLPressed = false;
volatile bool btnRPressed = false;

// Interrupt service
ISR(INT0_vect) {
  GIMSK &= ~(1 << INT0); // disables INT0 interrupt
  btnRPressed = true;
}

ISR(PCINT0_vect) {
  if(!(PINB & (1 << PINB4))){ // Checks if pin 4 is LOW
    btnLPressed = true;
  }
}

ISR(WDT_vect){
  wdtTicks++; //ticks every wdt interrupt
}

void WDTStart(){
  cli(); // disables other interrupts
  
  wdt_reset();
  MCUSR &= ~(1 << WDRF);
  WDTCR |= (1 << WDCE) | (1 << WDE); // "unlocks config", watchdog change enable, and system reset enable 1
  WDTCR = (1 << WDIE) | (1 << WDP3) | (1 << WDP0); // enable watchdog and interrupts every 8 seconds(WDP3 and WDP0 = 1)

  sei(); // enables other interrupts
}

void WDTStop(){
  cli();

  wdt_reset();
  MCUSR &= ~(1 << WDRF);
  WDTCR |= (1 << WDCE) | (1 <<WDE);
  WDTCR = 0x00; // disables watchdog
  
  sei();
}

// 38kHz carrier code
void irOn(){
  TCNT1 = 0; // reset counter
  OCR1A = FREQUENCY; // sets when to flip pin 1
  OCR1C = FREQUENCY; // sets when TCNT1 resets to 0
  TCCR1 = (1 << CTC1) | (1 << COM1A0) | (1 << CS10); // turns on CTC mode, toggle OC1A, prescale = 1
}

void irOff(){
  TCCR1 = 0; // disconects pin from timer1
  PORTB |= (1 << PIN_IR_LED); // force turn off LED
}

void sendByte(uint8_t byte){
  for(int i = 0; i<BITS; i++){ // HIGH for LED off, LOW for LED on
    irOn(); // Mark
    _delay_us(560); // more accurate delay
    irOff();

    if(byte & (1 << i)){ // checks if a bit is a 1 or 0
      _delay_us(1690);
    }else{
      _delay_us(560);
    }
  }
}

void sendCommand(uint8_t adr, uint8_t data){ // Uses NEC 32 bit data (Address, Inverted Address, Data, Inv Data)
  // HEADER
  irOn();
  _delay_us(9000);
  irOff();
  _delay_us(4500);

  // ADDRESS
  sendByte(adr);

  sendByte(~(adr));

  // COMMAND
  sendByte(data);

  sendByte(~(data));

  // FOOTER
  irOn();
  _delay_us(560);
  irOff();
}

// Sleep Code
void goToSleep(){
  while(!(PINB & (1 << PINB4)) || !(PINB & (1 << PINB2))){ // wait till pin 2 and 4 is HIGH
    delay(10);
  }
  delay(20); // debounce
  
  GIMSK |= (1 << INT0); // enables INT0 interrupt before sleep
  PRR |= (1 << PRTIM0) | (1 << PRTIM1); // disable timers

  set_sleep_mode(SLEEP_MODE_PWR_DOWN); // SM1 = 1, SM0 = 0
  sleep_enable();
  cli();
  sleep_bod_disable();
  sei();
  sleep_cpu(); // code stops at this line when sleeping

  sleep_disable(); // only runs when waken up
  PRR &= ~((1 << PRTIM0) | (1 << PRTIM1)); // Enable timers
}

void setup() {
  // turn off unused features to safe power
  ADCSRA &= ~(1 << ADEN); // turns off ADC block
  ACSR |= (1 << ACD); // turns off analog comparator
  DIDR0 = 0x3F & ~((1 << ADC1D) | (1 << ADC2D)); // turns off pin buffers except for pin 2 and 4
  PRR |= (1 << PRADC) | (1 << PRUSI); // turns off ADC and USI clocks
  
  // disable watchdog timer
  MCUSR &= ~(1 << WDRF);
  wdt_disable();

  // pullup unsused pins
  pinMode(3, INPUT_PULLUP);
  pinMode(0, INPUT_PULLUP);

  // active pins
  PORTB |= (1 << PIN_IR_LED); // turns off IR LED
  pinMode(PIN_IR_LED, OUTPUT);
  pinMode(PIN_INT_RIGHT, INPUT);
  pinMode(PIN_INT_LEFT, INPUT);

  // interupts
  MCUCR &= ~((1 << ISC01) | (1 << ISC00)); // The low level of INT0 generates an interrupt request
  GIMSK |= ((1 << INT0) | (1 << PCIE)); // Enable pin change interrupts
  PCMSK |= (1 << PCINT4);
}

void loop() {
  goToSleep();

  if (wdtTicks >= 3){
    STATE = 0x00; // after 24 seconds of inactivty after a small push command, the command is reseted to small push for all, instead of keeping it to big push
    wdtTicks = 0;
    WDTStop();
  }

  if(btnRPressed){
    btnRPressed = false;
    wdtTicks = 0;
    STATE &= ~(LEFT_COMMAND_MSK);

    if (!(STATE & RIGHT_COMMAND_MSK)){ // if state left is 0
      STATE |= RIGHT_COMMAND_MSK;
      WDTStart();
      sendCommand(ADDRESS, RIGHT_COMMAND_S);
    }else{
      STATE &= ~(RIGHT_COMMAND_MSK);
      WDTStop();
      sendCommand(ADDRESS, RIGHT_COMMAND_B);
    }
  }

  if(btnLPressed){
    btnLPressed = false;
    wdtTicks = 0;
    STATE &= ~(RIGHT_COMMAND_MSK);

    if (!(STATE & LEFT_COMMAND_MSK)){ // if state left is 0
      STATE |= LEFT_COMMAND_MSK;
      WDTStart();
      sendCommand(ADDRESS, LEFT_COMMAND_S);
    }else{
      STATE &= ~(LEFT_COMMAND_MSK);
      WDTStop();
      sendCommand(ADDRESS, LEFT_COMMAND_B);
    }
  }
}