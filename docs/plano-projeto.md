# Plano do Projeto — Visualizador musical estilo Milkdrop com rasterizador próprio

SIN5014 – Fundamentos de Processamento Gráfico · Matheus Rocha (graduação, nº USP 11885102) · 06/10 → 24/11/2026

---

## 1. Objetivo

Construir uma **animação em tempo real gerada a partir de uma música**, no estilo do Milkdrop (Winamp), sem OpenGL ou engine pronta.

![](imagens/milkdrop-1.png){height=3.2cm} ![](imagens/milkdrop-2.png){height=3.2cm} ![](imagens/milkdrop-3.png){height=3.2cm}

Referências: <https://en.wikipedia.org/wiki/MilkDrop> · <https://www.geisswerks.com/milkdrop/>

---

## 2. Requisitos

1. Implementar um pipeline de visualização 3D próprio que desenhe num framebuffer.
2. Extrair características do áudio (as batidas/BPM, por exemplo) e usá-las para animar a cena.
3. Aplicar efeitos de processamento de imagem sobre o frame anterior (feedback com zoom e rotação, blur, decaimento) para chegar no visual do Milkdrop.
4. Exibir o resultado em uma janela/GUI ou PNG/vídeo.
5. Rasterizador, pipeline e efeitos sem libs externas
6. Tempo real, combinando áudio, 3D e processamento de imagem
7. A animação reage visivelmente à música: uma batida muda a cena em menos de 1s.

---

## 3. Entregáveis planejados

| Marco | Data | Entrega | Requisito | Conceitos da disciplina |
|---|---|---|---|---|
| **Proposta** | **06/10** | Apresentação da proposta | Ideia, técnicas, escopo e cronograma apresentados | — |
| **Base gráfica** | 20/10 | Cubo 3D girando, com faces preenchidas e z-buffer correto | Saída funcionando; testes de matrizes e rasterização passando | Geometria e coordenadas; pipeline de visualização; traçado de retas e preenchimento de polígonos; estruturas de dados |
| **Intermediária** | **03/11** | A música controla a animação (resultado parcial) | Um arquivo de música toca e a cena reage às bandas e batidas; slides de andamento prontos | — |
| **Efeito Milkdrop** | 17/11 | Feedback, blur, paletas e presets | O visual se parece com o Milkdrop | Realce e suavização; cor e modelos de iluminação |
| **Final** | **24/11** | Código-fonte e apresentação final | Todos os requisitos atendidos | — |
