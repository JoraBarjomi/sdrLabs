#include <SoapySDR/Device.h>
#include <SoapySDR/Formats.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>

#include <algorithm>
#include <csignal>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include "gui/gui.h"
#include "utils/bitsGen.h"
#include "utils/convoltion.h"
#include "utils/mapper.h"
#include "utils/sync.h"

namespace {

constexpr size_t kSps = 10;
constexpr double kFreq1 = 800e6;
constexpr double kFreq2 = 850e6;

SharedData* g_shared = nullptr;
void on_sigint(int) {
  if (g_shared) g_shared->stop = true;
}

// Гарантирует не более одной копии GUI между процессами.
class GuiLock {
 public:
  bool try_acquire(const char* path = "/tmp/pluto_sdr_gui.lock") {
    fd_ = open(path, O_CREAT | O_RDWR, 0666);
    if (fd_ < 0) return false;
    if (flock(fd_, LOCK_EX | LOCK_NB) != 0) {
      close(fd_);
      fd_ = -1;
      return false;
    }
    return true;
  }
  ~GuiLock() {
    if (fd_ >= 0) {
      flock(fd_, LOCK_UN);
      close(fd_);
    }
  }

 private:
  int fd_ = -1;
};

SoapySDRDevice* make_device(const char* uri) {
  SoapySDRKwargs args = {};
  SoapySDRKwargs_set(&args, "driver", "plutosdr");
  SoapySDRKwargs_set(&args, "uri", uri);
  SoapySDRKwargs_set(&args, "direct", "1");
  SoapySDRKwargs_set(&args, "timestamp_every", "1920");
  SoapySDRKwargs_set(&args, "loopback", "0");
  SoapySDRDevice* sdr = SoapySDRDevice_make(&args);
  SoapySDRKwargs_clear(&args);
  return sdr;
}

int run_device(const char* uri, bool is_tx, SharedData& sh, bool feed_rx_to_gui,
               bool dual_mode) {
  const double sample_rate = 2e6;

  // 1. Формируем TX-сигнал локально (потокобезопасно)
  std::vector<uint8_t> bits;
  genBits(bits);
  const size_t n_sym = bits.size() / 2;
  std::vector<int16_t> sym(2 * n_sym);
  std::vector<int16_t> up(2 * n_sym * kSps);
  std::vector<int16_t> convolved(2 * n_sym * kSps);

  map_qpsk(bits, sym.data(), n_sym);
  upsample(sym.data(), up.data(), n_sym, kSps);

  std::vector<int16_t> h(kSps, 1);
  convolve(up.data(), n_sym * kSps, h.data(), h.size(), convolved.data());

  {
    std::lock_guard<std::mutex> lk(sh.mtx);
    if (!sh.tx_ready) {
      sh.tx_bits = bits;
      sh.tx_sym = sym;
      sh.tx_wave = convolved;
      sh.sps = kSps;
      sh.sample_rate = sample_rate;
      sh.tx_ready = true;
    }
  }

  // 2. Открываем устройство
  sh.push_log(std::string(is_tx ? "[TX] " : "[RX] ") + "Подключение к " + uri);
  SoapySDRDevice* sdr = make_device(uri);
  if (!sdr) {
    printf("Устройство не открылось: %s\n", uri);
    sh.push_log(std::string("Ошибка: устройство не открылось: ") + uri);
    return 1;
  }

  double rx_freq = is_tx ? kFreq2 : kFreq1;
  double tx_freq = is_tx ? kFreq1 : kFreq2;
  const char* filename = is_tx ? "txdata.pcm" : "rxdata.pcm";

  if (!dual_mode) {
    sh.rx_freq_hz.store(rx_freq);
    sh.tx_freq_hz.store(tx_freq);
  } else {
    if (is_tx) sh.tx_freq_hz.store(tx_freq);
    if (!is_tx) sh.rx_freq_hz.store(rx_freq);
  }

  SoapySDRDevice_setSampleRate(sdr, SOAPY_SDR_RX, 0, sample_rate);
  SoapySDRDevice_setSampleRate(sdr, SOAPY_SDR_TX, 0, sample_rate);
  SoapySDRDevice_setFrequency(sdr, SOAPY_SDR_RX, 0, rx_freq, NULL);
  SoapySDRDevice_setFrequency(sdr, SOAPY_SDR_TX, 0, tx_freq, NULL);

  size_t channels[] = {0};
  SoapySDRDevice_setGain(sdr, SOAPY_SDR_RX, 0, sh.rx_gain_db.load());
  SoapySDRDevice_setGain(sdr, SOAPY_SDR_TX, 0, sh.tx_gain_db.load());

  SoapySDRStream* rxStream = SoapySDRDevice_setupStream(
      sdr, SOAPY_SDR_RX, SOAPY_SDR_CS16, channels, 1, NULL);
  SoapySDRStream* txStream = SoapySDRDevice_setupStream(
      sdr, SOAPY_SDR_TX, SOAPY_SDR_CS16, channels, 1, NULL);
  if (!rxStream || !txStream) {
    sh.push_log("Ошибка: setupStream failed");
    if (rxStream) SoapySDRDevice_closeStream(sdr, rxStream);
    if (txStream) SoapySDRDevice_closeStream(sdr, txStream);
    SoapySDRDevice_unmake(sdr);
    return 1;
  }

  SoapySDRDevice_activateStream(sdr, rxStream, 0, 0, 0);
  SoapySDRDevice_activateStream(sdr, txStream, 0, 0, 0);

  const size_t rx_mtu = SoapySDRDevice_getStreamMTU(sdr, rxStream);
  const size_t tx_mtu = SoapySDRDevice_getStreamMTU(sdr, txStream);
  std::vector<int16_t> rx_buffer(2 * rx_mtu);
  std::vector<int16_t> rx_filt(2 * rx_mtu);
  std::vector<int16_t> tx_buff(2 * tx_mtu, 0);

  FILE* file = fopen(filename, "wb");
  if (!file) {
    perror(filename);
    sh.push_log(std::string("Ошибка открытия файла: ") + filename);
  }

  constexpr size_t header = 12;
  if (2 * tx_mtu > header) {
    const size_t payload = std::min(convolved.size(), 2 * tx_mtu - header);
    std::copy(convolved.begin(), convolved.begin() + payload,
              tx_buff.begin() + header);
  }

  if (feed_rx_to_gui)
    sh.sdr_ok = true;
  else
    sh.sdr_tx_ok = true;
  sh.push_log(std::string(is_tx ? "[TX] " : "[RX] ") +
              "Стримы запущены (MTU=" + std::to_string(rx_mtu) + ")");

  const long timeoutUs = 400000;
  long long last_time = 0;
  size_t buffers_read = 0;
  void* rx_buffs[] = {rx_buffer.data()};
  void* tx_buffs[] = {tx_buff.data()};

  while (!sh.stop) {
    // Применяем изменения усиления/частоты из GUI на лету
    if ((!dual_mode || !is_tx) && sh.rx_hw_dirty.exchange(false)) {
      const double f = sh.rx_freq_hz.load();
      const double g = sh.rx_gain_db.load();
      SoapySDRDevice_setFrequency(sdr, SOAPY_SDR_RX, 0, f, NULL);
      SoapySDRDevice_setGain(sdr, SOAPY_SDR_RX, 0, g);
      sh.push_log("[RX] Обновлено: F=" + std::to_string(f / 1e6) +
                  " МГц, Gain=" + std::to_string(g) + " дБ");
    }
    if ((!dual_mode || is_tx) && sh.tx_hw_dirty.exchange(false)) {
      const double f = sh.tx_freq_hz.load();
      const double g = sh.tx_gain_db.load();
      SoapySDRDevice_setFrequency(sdr, SOAPY_SDR_TX, 0, f, NULL);
      SoapySDRDevice_setGain(sdr, SOAPY_SDR_TX, 0, g);
      sh.push_log("[TX] Обновлено: F=" + std::to_string(f / 1e6) +
                  " МГц, Gain=" + std::to_string(g) + " дБ");
    }

    int flags = 0;
    long long timeNs = last_time;
    const int sr = SoapySDRDevice_readStream(sdr, rxStream, rx_buffs, rx_mtu,
                                             &flags, &timeNs, timeoutUs);

    if (sr > 0 && feed_rx_to_gui) {
      convolve(rx_buffer.data(), static_cast<size_t>(sr), h.data(), h.size(),
               rx_filt.data(), static_cast<int32_t>(h.size()));

      auto sync =
          find_barker(rx_filt.data(), static_cast<size_t>(sr), kSps, 0.65);
      if (sync.found) {
        const double cfo_hz =
            sync.dphi_sym * (sh.sample_rate / kSps) / (2.0 * M_PI);
        std::string msg = decode_qpsk_ascii(
            rx_filt.data(), static_cast<size_t>(sr), kSps, sync, 13);
        if (!msg.empty()) {
          printf("SYNC [idx=%zu, corr=%.2f, CFO=%.0f Hz]: \"%s\"\n",
                 sync.peak_idx, sync.peak_val, cfo_hz, msg.c_str());
          sh.push_log("RX: " + msg);
        }
      }

      {
        std::lock_guard<std::mutex> lk(sh.mtx);
        sh.rx.assign(rx_filt.begin(), rx_filt.begin() + 2 * sr);
      }
      sh.rx_seq.fetch_add(1, std::memory_order_relaxed);
      sh.buffers.fetch_add(1, std::memory_order_relaxed);
      sh.last_time_diff_ns.store(timeNs - last_time);
      sh.last_time_ns.store(timeNs);
    }

    last_time = timeNs;
    const long long tx_time = last_time + (4LL * 1000 * 1000);

    if (tx_buff.size() >= header) {
      tx_buff[0] = static_cast<int16_t>(0xffff);
      tx_buff[1] = static_cast<int16_t>(0xffff);
      tx_buff[10] = static_cast<int16_t>(0xffff);
      tx_buff[11] = static_cast<int16_t>(0xffff);
      for (size_t i = 0; i < 8; i++) {
        uint8_t b = static_cast<uint8_t>((tx_time >> (i * 8)) & 0xff);
        tx_buff[2 + i] = static_cast<int16_t>(b << 4);
      }
    }

    if ((buffers_read % 2 == 0) && sh.tx_enabled.load()) {
      flags = SOAPY_SDR_HAS_TIME;
      const int st = SoapySDRDevice_writeStream(
          sdr, txStream, (const void* const*)tx_buffs, tx_mtu, &flags, tx_time,
          timeoutUs);
      if (static_cast<size_t>(st) != tx_mtu) {
        sh.tx_failed.fetch_add(1, std::memory_order_relaxed);
      } else {
        sh.tx_sent.fetch_add(1, std::memory_order_relaxed);
      }
    }

    if (file && sr > 0) {
      fwrite(rx_buffer.data(), sizeof(int16_t), 2 * static_cast<size_t>(sr),
             file);
    }
    buffers_read++;
  }

  if (feed_rx_to_gui)
    sh.sdr_ok = false;
  else
    sh.sdr_tx_ok = false;

  if (file) fclose(file);
  SoapySDRDevice_deactivateStream(sdr, rxStream, 0, 0);
  SoapySDRDevice_deactivateStream(sdr, txStream, 0, 0);
  SoapySDRDevice_closeStream(sdr, rxStream);
  SoapySDRDevice_closeStream(sdr, txStream);
  SoapySDRDevice_unmake(sdr);
  return 0;
}

}  // namespace

int main(int argc, char* argv[]) {
  std::vector<std::string> pos;
  int gui_override = 0;  // 0 = auto, 1 = force on, -1 = force off

  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--gui") == 0) {
      gui_override = 1;
    } else if (strcmp(argv[i], "--no-gui") == 0) {
      gui_override = -1;
    } else {
      pos.emplace_back(argv[i]);
    }
  }

  if (pos.empty()) {
    printf("Использование:\n");
    printf("  %s rx [uri] [--no-gui]\n", argv[0]);
    printf("  %s tx [uri] [--gui]\n", argv[0]);
    printf("  %s both <tx_uri> <rx_uri> [--no-gui]\n", argv[0]);
    return 1;
  }

  const std::string mode = pos[0];
  if (mode != "rx" && mode != "tx" && mode != "both") {
    printf("Ошибка режима работы: %s (нужно rx, tx или both)\n", mode.c_str());
    return 1;
  }

  SharedData shared;
  shared.mode = mode;
  g_shared = &shared;
  signal(SIGINT, on_sigint);

  // По умолчанию: GUI открывается в rx и both, но НЕ в tx (чтобы не было 2
  // окон)
  bool want_gui = (mode != "tx");
  if (gui_override == 1) want_gui = true;
  if (gui_override == -1) want_gui = false;

  GuiLock gui_lock;
  if (want_gui && !gui_lock.try_acquire()) {
    printf("GUI уже запущен в другом процессе — работаю без окна.\n");
    want_gui = false;
  }

  int res_rx = 0, res_tx = 0;
  std::vector<std::thread> workers;

  if (mode == "both") {
    if (pos.size() < 3) {
      printf("Для режима both нужны оба URI: %s both <tx_uri> <rx_uri>\n",
             argv[0]);
      return 1;
    }
    shared.uri_tx = pos[1];
    shared.uri_rx = pos[2];
    workers.emplace_back([&] {
      res_tx = run_device(shared.uri_tx.c_str(), true, shared, false, true);
    });
    workers.emplace_back([&] {
      res_rx = run_device(shared.uri_rx.c_str(), false, shared, true, true);
    });
  } else {
    const std::string uri = pos.size() > 1 ? pos[1] : "usb:6.6.6";
    const bool is_tx = (mode == "tx");
    if (is_tx)
      shared.uri_tx = uri;
    else
      shared.uri_rx = uri;
    workers.emplace_back([&, uri, is_tx] {
      res_rx = run_device(uri.c_str(), is_tx, shared, true, false);
    });
  }

  if (want_gui) {
    // SDL2/OpenGL всегда в главном потоке
    run_gui(shared);
    shared.stop = true;
  } else {
    printf("Режим %s (headless). Нажмите Ctrl+C для остановки.\n",
           mode.c_str());
  }

  for (auto& t : workers) {
    if (t.joinable()) t.join();
  }
  return res_rx | res_tx;
}