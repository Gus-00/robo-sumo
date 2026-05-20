//  LISTA DO QUE EU MUDEI:
// (mandei pro claude organizar essas anotações que eu tava com preguiça)
//
//  1. CONFLITO DE TIMER (bug sério que deixava o motor direito
//     doido): o IRremote usa o Timer 2 do Arduino por padrão,
//     e o pino 3 também usa o Timer 2 pro PWM. Segundo o Claude isso faria
//     o motor direito tremer ou não obedecer direito. Resolvi
//     mandando o IRremote usar o Timer 1 antes de qualquer
//     include, com o #define lá em cima.
//
//  3. ESTADO EMPURRANDO NUNCA ERA ATIVADO (código morto): a
//     função empurrartras() existia, tinha case no switch, mas
//     nenhuma parte do código definia estadoAtual = EMPURRANDO.
//     Resolvi ativando esse estado dentro de ataqueFrenteEAtaque()
//     quando a distância confirma que o inimigo tá bem colado.
//
//  4. DELAY BLOQUEANTE DURANTE ATAQUE (bug perigoso): estava
//     delay(800) e delay(2000) dentro das funções de ataque e
//     empurrar. O problema é que enquanto o Arduino tá no delay,
//     ele não checa a borda, e o robô podia cair da arena sem
//     reagir. Substituí por millis() que agora ele vai checar a
//     borda enquanto empurra.
//
//  5. CURVADIREITA E CURVAESQUERDA COM NOMES TROCADOS: 
//     em curvadireita(), o motor esquerdo recebia a
//     velocidade reduzida e o direito recebia a cheia aí o
//     pobe do robô ia fazer a curva pra esquerda e nao pra direita.
//
//  6. CONDIÇÃO DE FLANQUEAMENTO INVERTIDA:
//     estava `distancia > ultimaDistancia + 5` pra detectar que
//     cheguei atrás do inimigo, mas se a distância AUMENTOU
//     significa que me afastei, não cheguei atrás. Corrigi pra
//     `distancia < ultimaDistancia - 5` (distância diminuindo
//     bastante = passei pelo lado e tô chegando por trás).
//
//  7. DESLIGAR POR IR NÃO FUNCIONAVA: estava definido
//     CODIGO_DESLIGAR = 0x47 mas nunca verificava ele no loop().
//     Coloquei a checagem do IR no início do loop().
//
//  8. ORGANIZAÇÃO BASE: só troquei o ataquefoda() pra
//     ataqueFrenteEAtaque() KKKKKKKKKKKKK,
//     e reorganizei os cases do switch
//

// MUDANÇA 1: precisa vir ANTES do include do IRremote
// pra evitar conflito com o Timer 2 que o pino 3 (PWMB) usa
#define IR_USE_TIMER1

#include <Arduino.h>
#include <HCSR04.h>
#include <IRremote.hpp>

UltraSonicDistanceSensor distanceSensor(6, 7); 

// Distâncias de referência (tá em cm)
const int DISTANCIA_DETECCAO  = 50; // começa a prestar atenção no inimigo
const int DISTANCIA_ATAQUE    = 25; // tá perto o suficiente pra partir pra cima
const int DISTANCIA_CONTORNO  = 40; // tá perto mas não dá pra atacar de frente, então flanqueia
const int LIMIAR_BORDA        = 500; // sensor IR abaixo disso = borda detectada

// Velocidades
const int VELOCIDADENORMAL    = 180;
const int VELOCIDADEATAQUE    = 230;
const int VELOCIDADECONTORNO  = 150;
const int VELOCIDADEROTACAO   = 200;

// Tempos
const int TEMPORECUO  = 300; // ms que recua ao detectar borda
const int INTERVALO   = 50;  // delay geral do loop em ms

// Pinos dos motores
#define INT1 8   // frente motor esquerdo
#define INT2 9   // trás motor esquerdo
#define PWMA 10  // velocidade motor esquerdo

#define INT3 4   // frente motor direito
#define INT4 5   // trás motor direito
#define PWMB 3   // velocidade motor direito

// Pinos dos sensores IR de borda
#define IR_ESQUERDO 11
#define IR_DIREITO  12

// Controle geral
bool roboativo = false;

// Códigos do controle IR
const uint16_t CODIGO_LIGAR    = 0x45;
const uint16_t CODIGO_DESLIGAR = 0x47;

// ESTADOS
enum EstadoRobo {
    BUSCANDO,
    FLANQUEANDO_ESQUERDA,
    FLANQUEANDO_DIREITA,
    ATACANDO_FRENTE,   // MUDANÇA 2: agora tem case no switch, que tava sem
    RECUANDO_BORDA,
    EMPURRANDO         // MUDANÇA 3: agora é pra estar ativando
};

EstadoRobo estadoAtual = BUSCANDO;

float ultimaDistancia    = 0.0;
int   ladoFlanco         = 0;     // 0=indefinido, 1=esquerda, 2=direita
unsigned long tempoInicioFlanco = 0;
bool  atrasdoalvo        = false;


//  FUNÇÕES DE MOVIMENTO

void moverFrente(int velocidade) {
    digitalWrite(INT1, HIGH);
    digitalWrite(INT2, LOW);
    analogWrite(PWMA, velocidade);

    digitalWrite(INT3, HIGH);
    digitalWrite(INT4, LOW);
    analogWrite(PWMB, velocidade);
}

void moverTras(int velocidade) {
    digitalWrite(INT1, LOW);
    digitalWrite(INT2, HIGH);
    analogWrite(PWMA, velocidade);

    digitalWrite(INT3, LOW);
    digitalWrite(INT4, HIGH);
    analogWrite(PWMB, velocidade);
}

void parar() {
    digitalWrite(INT1, LOW);
    digitalWrite(INT2, LOW);
    digitalWrite(INT3, LOW);
    digitalWrite(INT4, LOW);
}

void rotacaoEsquerda(int velocidade) {
    digitalWrite(INT1, LOW);
    digitalWrite(INT2, HIGH);
    analogWrite(PWMA, velocidade);

    digitalWrite(INT3, HIGH);
    digitalWrite(INT4, LOW);
    analogWrite(PWMB, velocidade);
}

void rotacaoDireita(int velocidade) {
    digitalWrite(INT1, HIGH);
    digitalWrite(INT2, LOW);
    analogWrite(PWMA, velocidade);

    digitalWrite(INT3, LOW);
    digitalWrite(INT4, HIGH);
    analogWrite(PWMB, velocidade);
}

// MUDANÇA 5: as duas funções tavam com os nomes trocados.
// Na curvaDireita, o motor precisa ir mais devagar é o motor DIREITO

void curvaDireita(int velocidade) {
    // motor esquerdo cheio, motor direito reduzido -> vira pra direita
    digitalWrite(INT1, HIGH);
    digitalWrite(INT2, LOW);
    analogWrite(PWMA, velocidade);        // esquerdo: velocidade cheia

    digitalWrite(INT3, HIGH);
    digitalWrite(INT4, LOW);
    analogWrite(PWMB, velocidade * 0.6); // direito: mais lento -> curva pra direita
}

void curvaEsquerda(int velocidade) {
    // motor esquerdo reduzido, motor direito cheio -> vira pra esquerda
    digitalWrite(INT1, HIGH);
    digitalWrite(INT2, LOW);
    analogWrite(PWMA, velocidade * 0.6); // esquerdo: mais lento -> curva pra esquerda

    digitalWrite(INT3, HIGH);
    digitalWrite(INT4, LOW);
    analogWrite(PWMB, velocidade);        // direito: velocidade cheia
}


//  EMPURRAR (com checagem de borda: MUDANÇA 4)
//  Antes estava delay(2000) e o robô podia cair sem reagir.
//  Agora coloquei millis() e checa a borda enquanto empurra.

void empurrarComSeguranca() {
    unsigned long tempoInicio = millis();

    while (millis() - tempoInicio < 2000) {
        int irEsq = analogRead(IR_ESQUERDO);
        int irDir = analogRead(IR_DIREITO);

        // se ele detectar borda enquanto empurra, recua imediatamente
        if (irEsq < LIMIAR_BORDA || irDir < LIMIAR_BORDA) {
            moverTras(VELOCIDADENORMAL);
            delay(300);
            parar();
            atrasdoalvo = false;
            estadoAtual = BUSCANDO;
            return;
        }

        moverFrente(VELOCIDADEATAQUE + 25);
        delay(INTERVALO);
    }

    parar();
    delay(200);
    atrasdoalvo  = false;
    estadoAtual  = BUSCANDO;
}


//  LÓGICA DE FLANQUEAMENTO

void flanqueamento(int lado) {
    float distancia = distanceSensor.measureDistanceCm();

    // perdeu o inimigo de vista, volta a buscar
    if (distancia > DISTANCIA_DETECCAO || distancia <= 0) {
        estadoAtual = BUSCANDO;
        return;
    }

    if (lado == 1) {
        curvaEsquerda(VELOCIDADECONTORNO);
    } else {
        curvaDireita(VELOCIDADECONTORNO);
    }

    // MUDANÇA 6: antes era distancia > ultimaDistancia + 5
    // Se a distância DIMINUIU bastante, passei pelo lado e tô
    // chegando por trás -> hora de atacar de frente.
    if (ultimaDistancia > 0 && distancia < ultimaDistancia - 5) {
        atrasdoalvo = true;
        estadoAtual = ATACANDO_FRENTE;
        return;
    }

    ultimaDistancia = distancia;

    // timeout: se demorou mais de 2s flanqueando e não chegou atrás,
    // desiste e volta a buscar
    if (millis() - tempoInicioFlanco > 2000) {
        estadoAtual = BUSCANDO;
    }
}

// Alterna entre flanco esquerdo e direito a cada chamada
int escolherLadoFlanco() {
    static int ultimoLado = 0;

    if (ultimoLado == 1) {
        ultimoLado = 2;
        return 2;
    } else {
        ultimoLado = 1;
        return 1;
    }
}


//  DECISÃO DE ATAQUE (MUDANÇA 3 + MUDANÇA 8)
//  Agora quando o inimigo estiver colado, então ativa EMPURRANDO

void ataqueFrenteEAtaque(float distancia) {

    if (distancia <= 0) return; // leitura inválida, ignora

    if (distancia < DISTANCIA_ATAQUE) {
        // inimigo muito perto: vai com tudo e entra em modo EMPURRANDO
        moverFrente(VELOCIDADEATAQUE);
        delay(200); // delay curto só pra dar o impulso inicial

        float novaDistancia = distanceSensor.measureDistanceCm();
        if (novaDistancia > 0 && novaDistancia < DISTANCIA_ATAQUE) {
            // ainda tá colado: ativa EMPURRANDO (MUDANÇA 3)
            estadoAtual = EMPURRANDO;
        } else {
            estadoAtual = BUSCANDO;
        }

    } else if (distancia < DISTANCIA_CONTORNO) {
        // inimigo na faixa de contorno: flanqueia se ainda não tiver flanqueando
        if (estadoAtual != FLANQUEANDO_ESQUERDA && estadoAtual != FLANQUEANDO_DIREITA) {
            ladoFlanco         = escolherLadoFlanco();
            tempoInicioFlanco  = millis();
            ultimaDistancia    = distancia;

            estadoAtual = (ladoFlanco == 1) ? FLANQUEANDO_ESQUERDA : FLANQUEANDO_DIREITA;
        }

    } else if (distancia < DISTANCIA_DETECCAO) {
        // inimigo detectado mas ainda longe: avança devagar
        moverFrente(VELOCIDADENORMAL);

    } else {
        // nada na frente: continua buscando (o loop de busca)
        estadoAtual = BUSCANDO;
    }
}


//  SETUP
void setup() {
    Serial.begin(9600);

    pinMode(INT1, OUTPUT);
    pinMode(INT2, OUTPUT);
    pinMode(PWMA, OUTPUT);
    pinMode(INT3, OUTPUT);
    pinMode(INT4, OUTPUT);
    pinMode(PWMB, OUTPUT);

    pinMode(IR_ESQUERDO, INPUT);
    pinMode(IR_DIREITO,  INPUT);

    IrReceiver.begin(2, ENABLE_LED_FEEDBACK);

    // fica parado esperando o sinal de ligar pelo controle
    while (!roboativo) {
        if (IrReceiver.decode()) {
            if (IrReceiver.decodedIRData.command == CODIGO_LIGAR) {
                roboativo = true;
            }
            IrReceiver.resume();
        }
        delay(500);
    }

    delay(1000); // pausa de 1s antes de começar
}


//  LOOP PRINCIPAL
void loop() {

    // MUDANÇA 7: checa se veio sinal pra desligar pelo IR
    if (IrReceiver.decode()) {
        if (IrReceiver.decodedIRData.command == CODIGO_DESLIGAR) {
            roboativo = false;
            parar();
        }
        IrReceiver.resume();
    }

    if (!roboativo) return;

    float distancia = distanceSensor.measureDistanceCm();
    int   irEsq     = analogRead(IR_ESQUERDO);
    int   irDir     = analogRead(IR_DIREITO);

    // VERIFICAÇÂO DE BORDA!!!
    if (irEsq < LIMIAR_BORDA || irDir < LIMIAR_BORDA) {
        estadoAtual = RECUANDO_BORDA;
        moverTras(VELOCIDADENORMAL);
        delay(TEMPORECUO);

        // rotaciona pra se afastar da borda
        if (irEsq < LIMIAR_BORDA && irDir < LIMIAR_BORDA) {
            // os dois detectaram borda: então tá num canto, rotaciona mais
            rotacaoDireita(VELOCIDADEROTACAO);
            delay(600);
        } else if (irEsq < LIMIAR_BORDA) {
            // borda à esquerda: rotaciona pra direita
            rotacaoDireita(VELOCIDADEROTACAO);
            delay(400);
        } else {
            // borda à direita: rotaciona pra esquerda
            rotacaoEsquerda(VELOCIDADEROTACAO);
            delay(400);
        }

        parar();
        delay(200);
        estadoAtual = BUSCANDO;
        return;
    }

    // ESTADOS
    switch (estadoAtual) {

        case BUSCANDO:
            // sem inimigo na frente: então gira devagar pra procurar
            if (distancia <= 0 || distancia >= DISTANCIA_DETECCAO) {
                rotacaoDireita(VELOCIDADEROTACAO - 30);
            } else {
                ataqueFrenteEAtaque(distancia);
            }
            break;

        case FLANQUEANDO_ESQUERDA:
            flanqueamento(1);
            break;

        case FLANQUEANDO_DIREITA:
            flanqueamento(2);
            break;

        // MUDANÇA 2: case que tava faltando, agora é pra atacar de frente msm
        case ATACANDO_FRENTE:
            moverFrente(VELOCIDADEATAQUE);
            // checa se ainda tem inimigo na frente
            {
                float d = distanceSensor.measureDistanceCm();
                if (d <= 0 || d > DISTANCIA_DETECCAO) {
                    estadoAtual = BUSCANDO;
                } else if (d < DISTANCIA_ATAQUE) {
                    estadoAtual = EMPURRANDO;
                }
            }
            break;

        // MUDANÇA 3: agora esse estado é ativado e executa empurrar
        case EMPURRANDO:
            empurrarComSeguranca();
            estadoAtual = BUSCANDO;
            break;

        default:
            estadoAtual = BUSCANDO;
            break;
    }

    delay(INTERVALO);
}