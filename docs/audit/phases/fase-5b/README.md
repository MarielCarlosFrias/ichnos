# Fase 5b - Teste automatizado do fluxo principal (D5)

Caso novo em ichnos_gui_tests (5/5 verdes, release e ASan/UBSan):

1. abre uma imagem no painel de vetorizacao (mesmo caminho do drop);
2. espera o trabalhador terminar e valida documento + chips de paleta;
3. exporta o documento tracado para SVG (escrita atomica) e re-le com o parser:
   a ida e volta funciona, com objetos e sem avisos.

Fecha o item "teste de GUI automatizado nos fluxos principais" do D5 para o caminho
feliz; os caminhos de erro (imagem invalida, cancelamento) ficam para a proxima
rodada.
