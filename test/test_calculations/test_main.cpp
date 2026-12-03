#include <unity.h>
#include <stdio.h>
#include <Calculations.h>
#include <Logger.h>

double zwiftGears[] = {0.75, 0.87, 0.99, 1.11, 1.23, 1.38, 1.53, 1.68, 1.86, 2.04, 2.22, 2.40, 2.61, 2.82, 3.03, 3.24, 3.49, 3.74, 3.99, 4.24, 4.54, 4.84, 5.14, 5.49};

double totalWeight = 100.0 + 10.0; // 100kg user and 10kg bike weight
double defaultGearRatio = double(34) / double(14); // chainring 34 and sprocket 14 teeth
double cadence = 70;
double gearRatio = 2.4;
double pi = 3.14159;
double grade = 1;
double measuredSpeed = 5;
uint16_t maximumResistance = 200; // 200 N
uint16_t difficulty = 100; // 100% -> 1:1

void test_trackresistance(void) {
  //Logger::defaultLogLevel = LOG_LEVEL_DEBUG;

  uint16_t resistanceGrade;
  double gearedGrade;
  int gearNumber = 1;
  for(double zwiftGear : zwiftGears) {
    resistanceGrade = Calculations::calculateFECTrackResistanceGrade(totalWeight, grade, measuredSpeed, cadence, zwiftGear, defaultGearRatio, difficulty);
    gearedGrade = (resistanceGrade - 0x4E20) / 100.0;
    log_i("Zwift gear %d (%f) - Requested grade: %f -> Geared grade: %f", gearNumber, zwiftGear, grade, gearedGrade);
    gearNumber++;
  }
  
  TEST_ASSERT(true);
}

void test_basicresistance(void) {
  //Logger::defaultLogLevel = LOG_LEVEL_DEBUG;

  uint8_t basicResistancePercentageValue;
  double gearedResistance;
  int gearNumber = 1;
  for(double zwiftGear : zwiftGears) {
    basicResistancePercentageValue = Calculations::calculateFECBasicResistancePercentageValue(totalWeight, grade, measuredSpeed, cadence, zwiftGear, defaultGearRatio, maximumResistance, difficulty);
    gearedResistance = basicResistancePercentageValue / 200.0 * maximumResistance;
    log_i("Zwift gear %d (%f) -> Resistance: %fN (%f%% of %dN)", gearNumber, zwiftGear, gearedResistance, basicResistancePercentageValue / 2.0, maximumResistance);
    gearNumber++;
  }
  
  TEST_ASSERT(true);
}

void test_targetpower(void) {
  //Logger::defaultLogLevel = LOG_LEVEL_DEBUG;

  uint16_t targetPowerValue;
  int gearNumber = 1;
  for(double zwiftGear : zwiftGears) {
    targetPowerValue = Calculations::calculateFECTargetPowerValue(totalWeight, grade, measuredSpeed, cadence, zwiftGear, defaultGearRatio, difficulty);
    log_i("Zwift gear %d (%f) -> Target power value: %d (%dW)", gearNumber, zwiftGear, targetPowerValue, targetPowerValue / 4);
    gearNumber++;
  }
  
  TEST_ASSERT(true);
}

#include <cmath>

// trainer braking model measured on the CYCPLUS T2: force = 18N + 4N per percent grade
static double t2Power(int16_t grade, double trainerSpeed) {
  return (18.0 + 4.0 * grade / 100.0) * trainerSpeed;
}

void test_ftms_geared_grade_reproduces_road_power(void) {
  double roads[] = {-2, 0, 3, 6};
  for (double road : roads) {
    for (uint8_t cad = 60; cad <= 100; cad += 20) {
      double trainerSpeed = cad / 60.0 * 6.39;  // T2: ~6.39m per crank revolution
      for (double gear : zwiftGears) {
        int16_t grade = Calculations::calculateFTMSGearedGrade(totalWeight, road, trainerSpeed, cad, gear, defaultGearRatio, difficulty, 18.0, 4.0, -5.0, 20.0);
        if (grade <= -500 || grade >= 2000) continue;  // clamped, trainer can't reproduce it
        double expected = Calculations::calculateVirtualRoadPower(totalWeight, road, cad, gear, difficulty);
        double actual = t2Power(grade, trainerSpeed);
        char msg[160];
        snprintf(msg, sizeof(msg), "road %.0f%% cad %d gear %.2f: expected %.0fW actual %.0fW", road, cad, gear, expected, actual);
        TEST_ASSERT_TRUE_MESSAGE(fabs(expected - actual) <= 2.0, msg);
      }
    }
  }
}

void test_ftms_geared_grade_harder_gear_means_more_power(void) {
  double previous = -1e9;
  double trainerSpeed = 80 / 60.0 * 6.39;
  for (double gear : zwiftGears) {
    int16_t grade = Calculations::calculateFTMSGearedGrade(totalWeight, 0, trainerSpeed, 80, gear, defaultGearRatio, difficulty, 18.0, 4.0, -5.0, 20.0);
    double power = t2Power(grade, trainerSpeed);
    log_i("gear %.2f -> grade %.2f%% -> %.0fW at 80rpm", gear, grade / 100.0, power);
    TEST_ASSERT_TRUE(power >= previous);
    previous = power;
  }
}

void test_ftms_geared_grade_is_clamped(void) {
  TEST_ASSERT_EQUAL_INT16(2000, Calculations::calculateFTMSGearedGrade(totalWeight, 15, 9, 90, 5.49, defaultGearRatio, difficulty, 18.0, 4.0, -5.0, 20.0));
  TEST_ASSERT_EQUAL_INT16(-500, Calculations::calculateFTMSGearedGrade(totalWeight, -10, 9, 90, 0.75, defaultGearRatio, difficulty, 18.0, 4.0, -5.0, 20.0));
}

int main(int argc, char **argv) {
  Logger::defaultLogLevel = LOG_LEVEL_INFO;
  UNITY_BEGIN();
  //RUN_TEST(test_basicresistance);
  //RUN_TEST(test_trackresistance);
  RUN_TEST(test_targetpower);
  RUN_TEST(test_ftms_geared_grade_reproduces_road_power);
  RUN_TEST(test_ftms_geared_grade_harder_gear_means_more_power);
  RUN_TEST(test_ftms_geared_grade_is_clamped);
  UNITY_END();
  return 0;
}