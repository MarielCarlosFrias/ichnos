# Fase 8 - Paleta interativa (fundir, trocar cor, ocultar)

Os chips de paleta do painel de vetorizacao passaram a ser interativos
(menu de contexto por chip):

* **Trocar cor...** - QColorDialog; reaplica o preenchimento do grupo e
  re-renderiza a previa;
* **Fundir em...** - submenu com as outras cores; reaplica o preenchimento do
  grupo escolhido e oculta o grupo esvaziado (mantem o SVG enxuto);
* **Ocultar esta cor** - marca o grupo como invisivel.

Apos qualquer edicao: previa e modo diferenca sao re-renderizados, os chips sao
reconstruidos e o botao "Apply to Editor" continua valido (o editor recebe o
documento editado).

## Implementacao

Operacoes em nivel de documento (reatribuicao de fill), portanto compoem-se com
o desfazer/refazer existente quando o documento chega ao editor. As funcoes
`palette_entries` / `emitted_palette` leem os grupos "Preenchimento #hex"
emitidos pelo pipeline.

## Verificacao

* novo teste de GUI: dois chips para uma imagem de duas cores, com tooltip e
  icone (ichnos_gui_tests: 3/3 verdes);
* release + ASan/UBSan: 5/5 testes verdes;
* build limpo com -Werror.

## Dividas honestas

* travar uma cor (fixar no pipeline e re-tracar) ainda nao existe: exige
  suporte no quantizador (sementes forcadas); hoje ocultar/ fundir cobre os
  casos de uso medidos;
* edicoes de paleta no painel ainda nao criam entradas de desfazer proprias
  (sao aplicadas ao documento de previa; o desfazer passa a valer apos o Apply);
* menus modais (QColorDialog/submenu) nao sao cobertos por teste automatico.
