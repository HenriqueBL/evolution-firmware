# Evolution FW 2.4 · material para comparação

## Pedido para o chat

Compare o tratamento de um mouse USB físico pelo Evolution com o [projeto HID-Arduino-HostShield na revisão analisada](https://github.com/fnskcjswo123/HID-Arduino-HostShield/tree/7758d98490047853312148ce51be779b8deab33f). Leia os dois códigos. Para cada conclusão, cite o arquivo e diferencie capacidade declarada, comportamento implementado e teste físico. Explique se funcionar como mouse no Windows basta para o launcher reconhecer a placa.

## Código Evolution disponível

- [Leitura dos relatórios do mouse](Evolution/leitura-mouse-hid.inc) contém as linhas 548 a 844 do sketch local, copiadas literalmente. Inclui os tipos de campo, a extração de valores e a classe que interpreta o descritor do mouse conectado ao Host Shield. É um trecho para leitura.
- [evo_siphash.h](Evolution/evo_siphash.h) é o arquivo completo com a implementação do algoritmo de autenticação.
- [Resultado da fixture test80](test80-fixture.json) registra 52 verificações e indica que o teste ocorreu sem USB físico.

O conjunto publicado é parcial. O sketch completo, evo_keyboard.h e evo_security.h não estão neste repositório. SHA-256 do sketch usado para extrair o trecho: `f551cd165b6cf98997e8accf9bd7bbc6a24b7d1be8e681a4cd6dc716721b78c7`.

## Dependências e limites da evidência

O script de build local referencia [Arduino AVR 1.8.8](https://github.com/arduino/ArduinoCore-avr/tree/1.8.8). A biblioteca USB Host Shield instalada informa versão 1.7.0. A revisão efetivamente gravada na placa, o modelo de mouse do cliente e medições físicas comparáveis de latência permanecem sem confirmação.

No projeto público, compare os exemplos RandomDelay, RandomDelay_RandomMove e Serial_InstantDragClick separadamente. O autor documenta testes com Glorious Model O.

## VID/PID — valores de referência e observação física

| Origem | VID | PID | Evidência |
|---|---|---|---|
| Leonardo, configuração padrão de compilação | 0x2341 | 0x8036 | Entradas leonardo.build.vid e leonardo.build.pid |
| Micro, configuração padrão de compilação | 0x2341 | 0x8037 | Entradas micro.build.vid e micro.build.pid |
| Placa com o Evolution FW 2.4 rodando | Desconhecido | Desconhecido | Não há captura USB vinculada à placa e à imagem analisadas neste material. |
| Mouse físico usado na comparação | Desconhecido | Desconhecido | Modelo e captura do mouse ligado diretamente ao PC ainda sem confirmação. |

Fonte dos valores padrão: [boards.txt do Arduino AVR 1.8.8](https://github.com/arduino/ArduinoCore-avr/blob/1.8.8/boards.txt). Para identificar o firmware em execução, a evidência relevante é o par observado pelo PC depois de terminada a inicialização da placa. Uma leitura feita durante o bootloader deve ser identificada separadamente.
