#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

struct SharedData {
  std::atomic<bool> stop{false};
  std::atomic<bool> sdr_ok{false};     // RX SDR готов
  std::atomic<bool> sdr_tx_ok{false};  // TX SDR в режиме
  std::atomic<size_t> buffers{0};
  std::atomic<size_t> tx_sent{0};
  std::atomic<size_t> tx_failed{0};
  std::atomic<uint64_t> rx_seq{0};

  std::atomic<long long> last_time_ns{0};
  std::atomic<long long> last_time_diff_ns{0};

  std::atomic<bool> tx_enabled{true};
  std::atomic<double> rx_freq_hz{800e6};
  std::atomic<double> tx_freq_hz{850e6};
  std::atomic<double> rx_gain_db{50.0};
  std::atomic<double> tx_gain_db{70.0};
  std::atomic<bool> rx_hw_dirty{false};
  std::atomic<bool> tx_hw_dirty{false};

  std::mutex mtx;

  std::string mode = "rx";
  std::string uri_rx;
  std::string uri_tx;

  // TX-эталон
  bool tx_ready = false;
  std::vector<uint8_t> tx_bits;
  std::vector<int16_t> tx_sym;
  std::vector<int16_t> tx_wave;
  size_t sps = 1;
  double sample_rate = 2e6;

  // Последний принятый RX-буфер
  std::vector<int16_t> rx;

  // Кольцевой лог событий
  std::deque<std::string> logs;

  void push_log(const std::string& msg) {
    std::lock_guard<std::mutex> lk(mtx);
    logs.push_back(msg);
    if (logs.size() > 200) logs.pop_front();
  }
};