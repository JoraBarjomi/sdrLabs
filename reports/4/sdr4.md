<div style="text-align: center; margin-top: 150px; margin-bottom: 250px;">
  <p style="font-size: 14px; text-transform: uppercase; letter-spacing: 2px;">Федеральное государственное образовательное бюджетное
учреждение высшего образования
«Сибирский государственный университет телекоммуникаций и
информатики» (ФГОБУ ВО «СибГУТИ»)</p>
  <h1 style="font-size: 36px; margin-top: 40px;">Отчет SDR №4</h1>
  <p style="font-size: 18px; color: gray;">Soapy SDR, Libio. Работа с буфером: получение цифровых IQ-отсчетов. Продолжение.</p>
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

На этом занятии продолжили разбирать работу с буфером SoapySDR. Нужно было понять, сколько отсчетов приходит за один вызов `readStream`, как они расположены в памяти и как использовать метки времени.

Поток создается в формате `CS16`: каждый комплексный отсчет — это два `int16` подряд, I и Q. Поэтому буфер выделяется размером `2 * rx_mtu`:

```cpp
SoapySDRStream *rxStream = SoapySDRDevice_setupStream(
    sdr, SOAPY_SDR_RX, SOAPY_SDR_CS16, channels, channel_count, NULL);

size_t rx_mtu = SoapySDRDevice_getStreamMTU(sdr, rxStream);
int16_t rx_buffer[2 * rx_mtu];
```

`MTU` — максимальное число комплексных отсчетов, которое возвращается за один вызов. В тестовой программе было 10 итераций чтения. Принятые отсчеты сохранялись в файл, а потом открывались в Python.

Чтение буфера и вывод времени:

```cpp
void *rx_buffs[] = {rx_buffer};
int flags;
long long timeNs;

int sr = SoapySDRDevice_readStream(sdr, rxStream, rx_buffs, rx_mtu, &flags,
                                   &timeNs, timeoutUs);

printf("Buffer: %lu - Samples: %i, Flags: %i, Time: %lli, TimeDiff: %lli\n",
       buffers_read, sr, flags, timeNs, timeNs - last_time);
last_time = timeNs;
```

`sr` показывает, сколько отсчетов реально пришло. `timeNs` — время, к которому относится буфер. `TimeDiff` — разница с предыдущим буфером, по ней видно, идут ли буферы подряд без пропусков.

Формат строки, которую выводит программа:

```text
Buffer: <номер> - Samples: <количество>, Flags: <флаги>, Time: <метка времени>, TimeDiff: <разница>
```

Конкретные значения зависят от запуска и от того, сколько отсчётов вернул `readStream`.

Отдельно разобрали служебные слова в буфере передачи. В `direct`-режиме начало блока занимает 12 элементов: два `int16` со значением `0xffff`, затем восемь слов с байтами 64-битной метки времени и еще два `0xffff`. Полезные I/Q начинаются после них, с 12-го элемента.

```cpp
for (size_t i = 0; i < 2; i++) {
  tx_buff[0 + i] = 0xffff;
  tx_buff[10 + i] = 0xffff;
}

long long tx_time = timeNs + (4 * 1000 * 1000);
for (size_t i = 0; i < 8; i++) {
  uint8_t tx_time_byte = (tx_time >> (i * 8)) & 0xff;
  tx_buff[2 + i] = tx_time_byte << 4;
}
```

Метка времени ставилась на 4 мс вперед от времени приема, чтобы буфер успел дойти до устройства. Сдвиг на 4 нужен потому, что ЦАП Pluto 12-битный, а отсчеты хранятся в 16-битном слове, сдвинутом влево. В тесте `writeStream` вызывался один раз при `buffers_read == 2`:

```cpp
if (buffers_read == 2) {
  flags = SOAPY_SDR_HAS_TIME;
  int st = SoapySDRDevice_writeStream(
      sdr, txStream, (const void *const *)tx_buffs, tx_mtu,
      &flags, tx_time, timeoutUs);
}
```

Принятые отсчеты сохраняли в файл `rxdata.pcm`. Для проверки использовался `plot.py`: он читает файл как `int16`, разделяет I и Q и строит графики I/Q и огибающей.

В результате стало понятно, что при работе с PlutoSDR нужно учитывать размер буфера, формат `CS16`, служебные слова с меткой времени и то, что передача планируется заранее. Это пригодилось дальше при передаче отсчетов между двумя SDR.
