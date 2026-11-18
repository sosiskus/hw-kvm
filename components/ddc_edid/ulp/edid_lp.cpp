#include <stdbool.h>
#include <stdint.h>

#include "soc/lp_gpio_struct.h"
#include "ulp_lp_core_utils.h"

// shared with main cpu as ulp_edid, ulp_sda_pin, ulp_scl_pin
extern "C" {
volatile uint8_t edid[128];
volatile uint32_t sda_pin, scl_pin;
}

class I2cSlave {
public:
  static constexpr int START = 256;
  static constexpr int STOP = 257;

  I2cSlave(uint32_t sda, uint32_t scl) {
    sda_ = 1u << sda;
    scl_ = 1u << scl;
  }

  void wait_start() const {
    while (true) {
      while (!idle())
        ;

      uint32_t v;
      do {
        v = bus();
      } while (is_idle(v));

      if ((v & scl_)) {
        return; // start condition
      }
    }
  }

  uint16_t read() const {
    wait_scl(0);

    uint8_t byte = 0;
    for (int i = 0; i < 8; ++i) {
      const auto bit = wait_scl(1) & sda_;

      auto v = bus();
      while (v & scl_) {
        if ((v & sda_) != bit) {
          return (bit ? START : STOP);
        }
        v = bus();
      }

      byte = byte << 1 | (bit ? 1 : 0);
    }
    return byte;
  }

  bool write(uint8_t byte) const {
    for (int i = 7; i >= 0; i--)
      send_bit(byte >> i & 1);

    set_sda(1); // release SDA for ACK/NACK
    const bool ack = !(wait_scl(1) & sda_);
    wait_scl(0);

    return ack;
  }

  // ack revieved byte
  void ack() const {
    send_bit(0);
    set_sda(1);
  }

  [[gnu::always_inline]] inline bool is_stop_start(uint16_t byte) const {
    return byte == START || byte == STOP;
  }

private:
  [[gnu::always_inline]] inline uint32_t bus() const { return LP_GPIO.in.val; }
  [[gnu::always_inline]] inline bool is_idle(uint32_t v) const {
    return (v & (sda_ | scl_)) == (sda_ | scl_);
  }
  [[gnu::always_inline]] inline bool idle() const { return is_idle(bus()); }

  // wait for SCL to be 1 or 0
  [[gnu::always_inline]] inline uint32_t wait_scl(bool level) const {
    while (true) {
      const auto v = bus();
      if (bool(v & scl_) == level)
        return v;
    }
  }

  // set SDA to 0 or 1
  [[gnu::always_inline]] inline void set_sda(bool level) const {
    if (level) {
      LP_GPIO.out_w1ts.val = sda_;
    } else {
      LP_GPIO.out_w1tc.val = sda_;
    }
  }

  [[gnu::always_inline]] inline void send_bit(bool bit) const {
    set_sda(bit);
    wait_scl(1);
    wait_scl(0);
  }

  uint32_t sda_, scl_;
};

int transaction(I2cSlave &i2c, uint8_t &req_offset) {
  const auto addr = i2c.read();
  if (i2c.is_stop_start(addr))
    return addr;

  // HDMI EDID is always at 0x50
  if (addr >> 1 != 0x50) {
    return I2cSlave::STOP; // NACK
  }

  i2c.ack();

  if (addr & 1) { // read

    while (i2c.write(edid[req_offset++ & 127]))
      ;

    return I2cSlave::STOP;

  } else { // write
    
    // read offset first
    const auto offset = i2c.read();
    if (i2c.is_stop_start(offset))
      return offset;
    req_offset = offset;
    i2c.ack();

    while (true) {
      const auto data = i2c.read();
      if (i2c.is_stop_start(data))
        return data;
      i2c.ack();
    }
  }
}

int main() {
  I2cSlave i2c(sda_pin, scl_pin);

  uint8_t req_offset = 0;
  while (true) {
    i2c.wait_start();

    // pc can send START multiple times, loop ntil STOP
    while (transaction(i2c, req_offset) != I2cSlave::STOP)
      ;
  }
}