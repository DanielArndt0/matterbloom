# Matterbloom

**Matterbloom** é um sandbox científico 2D em pixel art para PC, desenvolvido em C++17. No laboratório, você pode criar cenários, combinar materiais e observar suas interações físicas e químicas em tempo real.

## Recursos

- Simulação de líquidos com conservação de volume, pressão, densidade, viscosidade e mistura de água doce e salgada.
- Interação entre líquidos e sólidos, incluindo deslocamento, resistência ao movimento e transferência de impulso.
- Corpos rígidos com gravidade, colisões, rotação, atrito e fratura por impacto, utilizando Box2D.
- Materiais granulares, reações químicas, temperatura, gases, vento e eletricidade.
- Catálogo de objetos, ferramentas de construção, ligações físicas e seleção de materiais.
- Controle da velocidade da simulação, pausa, avanço por passo e salvamento de experimentos.
- Interface em pixel art com zoom, paleta de materiais e ferramentas contextuais.

## Imagens

![Interface do laboratório](docs/screenshots/laboratorio.png)

## Instalação

Requer Windows, CMake 3.22 ou superior e um compilador compatível com C++17 (MSVC ou MinGW-w64).

1. Baixe o código-fonte.
2. Execute `Build.cmd` na pasta do projeto.
3. Após a compilação, abra o executável Matterbloom.

A primeira compilação requer conexão com a internet para baixar SFML, Dear ImGui, ImGui-SFML e nlohmann/json. O Box2D está incluído no repositório.

**Compilação manual:**

```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 4
```

Execute o aplicativo na pasta que contém o executável e os arquivos de recursos.

## Como jogar

Escolha materiais e ferramentas na interface do laboratório para montar seus experimentos. O painel lateral permite configurar a bancada, o vento, a visualização e os salvamentos.

| Comando | Ação |
|---|---|
| Clique esquerdo | Aplicar a ferramenta selecionada |
| Clique direito | Mirar nas ferramentas de força |
| Roda do mouse | Ajustar tamanho ou intensidade da ferramenta |
| Ctrl + roda | Zoom |
| Botão central | Mover a câmera |
| Home | Enquadrar a montagem |
| F | Alternar aplicação contínua |
| Espaço / N | Pausar / avançar um passo |
| Ctrl+C / Ctrl+V | Copiar / colar a seleção |
| R | Girar a prévia de objeto ou seleção |
| Ctrl+Z / Ctrl+Y | Desfazer / refazer |

## Compatibilidade

A versão 1.1.0 utiliza o formato de salvamento MBWRLD15. O carregador reconhece formatos anteriores, mas os arquivos criados nesta versão não devem ser considerados compatíveis com a versão 1.0.0. O modo Mundo natural foi substituído pela experiência centrada no laboratório.

Mantenha uma cópia de seus salvamentos antes de atualizá-los.

## Testes

Windows:

```cmd
scripts\test-windows.cmd
```

Linux (núcleo da simulação, sem interface gráfica):

```bash
bash scripts/test-headless.sh
```

## Dependências e licenças

- [SFML](https://github.com/SFML/SFML)
- [Dear ImGui](https://github.com/ocornut/imgui)
- [ImGui-SFML](https://github.com/SFML/imgui-sfml)
- [nlohmann/json](https://github.com/nlohmann/json)
- [Box2D](vendor/box2d/LICENSE)
- [Pixelify Sans](assets/fonts/OFL.txt)

*Matterbloom utiliza aproximações físicas discretas e não substitui simulações científicas de engenharia.*
