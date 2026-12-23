<div style="text-align: center; margin-top: 150px; margin-bottom: 250px;">
  <p style="font-size: 14px; text-transform: uppercase; letter-spacing: 2px;">Федеральное государственное образовательное бюджетное
учреждение высшего образования
«Сибирский государственный университет телекоммуникаций и
информатики» (ФГОБУ ВО «СибГУТИ»)</p>
  <h1 style="font-size: 36px; margin-top: 40px;">Отчет SDR №7</h1>
  <p style="font-size: 18px; color: gray;">Работа с буфером: получение цифровых IQ-отсчетов. Приём-передача сэмплов на 2 SDR.</p>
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

На этой неделе в основном отлаживали передачу между двумя SDR. В предыдущей версии программа всегда открывала устройство по `usb:`, а аргумент `-ip` только разбирался, но не использовался:

```cpp
if (1) {
  SoapySDRKwargs_set(&args, "uri", "usb:");
} else {
  if (sdrIp != NULL) {
    std::string ip = std::string("ip:") + sdrIp;
    SoapySDRKwargs_set(&args, "uri", ip.c_str());
  }
}
```

Из-за этого нельзя было точно выбрать нужный PlutoSDR. В версии v0.1 URI стал браться из аргумента:

```cpp
const char* uri = "usb:6.6.6";
if (argc > 2) {
  uri = argv[2];
}

if (strcmp(argv[1], "rx") == 0) {
  return run(uri, false);
} else if (strcmp(argv[1], "tx") == 0) {
  return run(uri, true);
}
```

Также проверяли запуск потоков. Сначала оба потока активировались всегда, потом для проверки сделали активацию TX только в режиме `tx`:

```cpp
SoapySDRDevice_activateStream(sdr, rxStream, 0, 0, 0);
if (mode == 1) {
  SoapySDRDevice_activateStream(sdr, txStream, 0, 0, 0);
}
```

В итоге остановились на том, что оба потока создаются и активируются в `run()`, а передача планируется по времени. Для того чтобы пакет завершался, добавили флаг `SOAPY_SDR_END_BURST`:

```cpp
int txFlags = SOAPY_SDR_HAS_TIME | SOAPY_SDR_END_BURST;
int st = SoapySDRDevice_writeStream(sdr, txStream, tx_buffs, tx_mtu,
                                    &txFlags, tx_time, timeoutUs);
```

При отладке меняли параметры:

- частоту приёма и передачи: 400 МГц, 450 МГц, 868 МГц, потом 850/800 МГц;
- `sampleRate`: 4 МГц и 2 МГц;
- усиление RX: 30 и 60 дБ;
- усиление TX: 30 и 75 дБ;
- период отправки: каждый 2-й или каждый 20-й буфер.

После этих опытов остановились на 800/850 МГц и 2 МГц.

Для проверки передачи без модуляции сделали простой знакопеременный сигнал: знак менялся каждые 16 отсчётов.

```cpp
int sign = 1;
for (int i = 0; i < 2 * tx_mtu; i += 2) {
  if ((i / 2) % 16 == 0) {
    sign *= -1;
  }
  tx_buff[i] = (1000 << 4) * sign;
  tx_buff[i + 1] = (1000 << 4) * sign;
}
```

Это был удобный тестовый сигнал: если он доходил до приёмника, значит, частота, усиление и поток выбраны правильно.

Ещё добавили обработку `Ctrl+C`:

```cpp
static volatile int stop = 0;
static void on_sigint(int) { stop = 1; }
```

```cpp
signal(SIGINT, on_sigint);
while (!stop) {
  ...
}
```

Это позволило останавливать программу без аварийного завершения и закрывать потоки.

После отладки остановились на версии v0.1, которая описана в отчёте 5: режимы `rx` и `tx` запускаются отдельно, устройство выбирается по URI, передача ставится на 4 мс вперёд, а остановка выполняется по `Ctrl+C`.
