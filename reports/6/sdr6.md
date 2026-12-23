<div style="text-align: center; margin-top: 150px; margin-bottom: 250px;">
  <p style="font-size: 14px; text-transform: uppercase; letter-spacing: 2px;">Федеральное государственное образовательное бюджетное
учреждение высшего образования
«Сибирский государственный университет телекоммуникаций и
информатики» (ФГОБУ ВО «СибГУТИ»)</p>
  <h1 style="font-size: 36px; margin-top: 40px;">Отчет SDR №6</h1>
  <p style="font-size: 18px; color: gray;">Приём-передача сэмплов на 2 SDR. Свертка.</p>
</div>

<div style="text-align: right; margin-right: 50px;">
  <p><b>Выполнил:</b> Студент / Хоробров Георгий ИКС-433</p>
  <p><b>Проверил:</b> Преподаватель / Калачиков Александр Александрович</p>
</div>

<div style="text-align: center; margin-top: 150px;">
  <p>Новосибирск — 2026</p>
</div>

<div style="page-break-after: always;"></div>

---

### Выполнение работы:

На этой неделе продолжили работу с двумя PlutoSDR. Программа была разделена на два процесса: один работает в режиме `tx`, второй в режиме `rx`. Чтобы каждый процесс открывал своё устройство, в аргументах передавался IP-адрес:

```bash
./sdr -ip 192.168.2.1 -mode tx
./sdr -ip 192.168.3.1 -mode rx
```

Для работы с устройством сделали отдельный класс `SDR` (`sdr/sdr.hpp`, `sdr/sdr.cpp`). В нём задаются драйвер, URI, частота и усиление:

```cpp
constexpr int sample_rate = 1e6;
constexpr int rx_freq = 850e6;
constexpr int tx_freq = 800e6;
```

```cpp
SDR::SDR(std::string ip, SDRMode mode) : ip_(ip), mode_(mode) {
  SoapySDR::Kwargs args;
  args["driver"] = "plutosdr";
  args["uri"] = "ip:" + ip;
  args["direct"] = "0";
  args["loopback"] = "0";
  dev_ = SoapySDR::Device::make(args);

  if (mode == SDRMode::Tx) {
    dev_->setSampleRate(SOAPY_SDR_TX, 0, sample_rate);
    dev_->setFrequency(SOAPY_SDR_TX, 0, tx_freq);
    dev_->setGain(SOAPY_SDR_TX, 0, 50.0);
  } else if (mode == SDRMode::Rx) {
    dev_->setSampleRate(SOAPY_SDR_RX, 0, sample_rate);
    dev_->setFrequency(SOAPY_SDR_RX, 0, rx_freq);
    dev_->setGain(SOAPY_SDR_RX, 0, 50.0);
  }
}
```

Передатчик заполняет буфер постоянными значениями I и Q и отправляет 300 буферов с паузой в 1 секунду:

```cpp
for (size_t k = 0; k < 2 * mtu; k += 2) {
  txBuffer[k] = 777 << 4;
  txBuffer[k + 1] = 666 << 4;
}
```

```cpp
for (size_t j = 0; j < iteration_count; j++) {
  int flags = 0;
  long long timeNs = mySdr.device()->getHardwareTime();
  int samples = mySdr.device()->writeStream(txStream, buffs, mtu, flags,
                                            timeNs, timeoutUs);
  std::cout << "Samples sent: " << samples
            << " timeNS: " << timeNs << "\n";
  std::this_thread::sleep_for(std::chrono::seconds(1));
}
```

Приёмник читает буфер и пишет его в файл. Если `readStream` вернул ошибку, итерация не засчитывается:

```cpp
for (size_t buffers_read = 0; buffers_read < iteration_count;) {
  int flags = 0;
  long long timeNs = 0;
  int samples = mySdr.device()->readStream(rxStream, buffs, mtu, flags,
                                           timeNs, timeoutUs);
  if (samples < 0) {
    continue;
  }

  std::cout << "Samples readed: " << samples << "\n";
  if (file.is_open()) {
    file.write(reinterpret_cast<const char*>(rxBuffer.data()),
               2 * samples * sizeof(int16_t));
  }
  buffers_read++;
}
```

В этой версии принятые отсчёты писались в файл `txdata.bin`, потом имя исправили на `rxdata.pcm`. Также в отладке поправили частоты (850 МГц на приёмнике и 800 МГц на передатчике), выставили усиление 50 дБ, убрали `timestamp_every` и стали использовать `getHardwareTime()` для планирования передачи. Проверка `samples < 0` нужна, чтобы при таймауте буфер не записывался как нормальный.

Вывод передатчика:

```text
Samples sent: <samples> timeNS: <timeNs>
```

Вывод приёмника:

```text
Samples readed: <samples>
```

#### Свертка

На занятии разобрали свертку. Она используется для формирующего фильтра: каждый отсчёт входного сигнала умножается на коэффициенты фильтра и суммируется со сдвигом. Для I и Q считается отдельно:

```cpp
void convolve(const int16_t* in, size_t n, const int16_t* h, size_t h_len,
              int16_t* out) {
  for (size_t i = 0; i < n; i++) {
    int32_t acc_i = 0, acc_q = 0;
    for (size_t k = 0; k < h_len && k <= i; k++) {
      acc_i += in[2 * (i - k)] * h[k];
      acc_q += in[2 * (i - k) + 1] * h[k];
    }
    out[2 * i] = static_cast<int16_t>(acc_i);
    out[2 * i + 1] = static_cast<int16_t>(acc_q);
  }
}
```

В проекте свертка применялась к сигналу после `upsample`:

```cpp
constexpr size_t sps = 10;

std::vector<int16_t> h(sps, 1);
convolve(up.data(), n_sym * sps, h.data(), h.size(), convolved.data());
```

Фильтр `h` из 10 единиц — простой прямоугольный. Свертка растягивает каждый символ на 10 отсчётов и задаёт форму импульса. Позже с этой же функцией сделали согласованный фильтр на приёмнике, только с нормировкой, чтобы не было переполнения `int16_t`.

В результате получилось передавать и принимать IQ-отсчёты между двумя PlutoSDR, а также стало понятно, как работает свертка в тракте передачи.
