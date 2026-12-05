#ifndef TERM_H
#define TERM_H

// implements a REPL
// use '>' to hint user input
// input `/new` to switch to a brand-new session
// input `/new xxx` to resume or start a brand-new session at path `xxx`
// input `/help` to print user manual
// input `/quit` or `/exit` to exit the app
// input `/thinking enabled` to turn on thinking
// input `/thinking disabled` to turn off thinking
// input `/thinking xxx` to set reasoning efforts
// for example `/thinking high` means setting reasoning efforts to `high`
// input `/model model-id` to change the model
// otherwise feed user input to the llm
int term_loop(int argc, char** argv);

#endif