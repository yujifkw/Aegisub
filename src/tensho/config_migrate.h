// Tensho Edition: migrações únicas de opções (etapa 2.5). Lista em `Tensho/Config Migrations`.

#pragma once

namespace tensho::migrate {

/// Roda as migrações que ainda não rodaram. Chamar logo depois de carregar o config.json.
void Run();

}
