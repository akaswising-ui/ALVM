#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <fstream>
#include <filesystem>
#include <chrono>
#include <random>
#include <cstdlib>
#include <cerrno>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <queue>
#include <stdexcept>
#include <sstream>
#include <string>
#include <utility>
#include <variant>
#include <vector>
#if !defined(_WIN32)
#include <netdb.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#endif

namespace al {
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
struct Token { std::string text; int line=1, col=1; };

static std::vector<Token> lex(const std::string& src) {
  std::vector<Token> out; size_t i=0; int line=1,col=1;
  auto advance=[&](){ char c=src[i++]; if(c=='\n'){++line;col=1;}else ++col; return c; };
  while(i<src.size()) {
    char c=src[i];
    if(std::isspace(static_cast<unsigned char>(c))){advance();continue;}
    if(c=='/' && i+1<src.size() && src[i+1]=='/'){while(i<src.size()&&src[i]!='\n')advance();continue;}
    if(c=='/' && i+1<src.size() && src[i+1]=='*'){int sl=line,sc=col;advance();advance();bool closed=false;while(i<src.size()){if(src[i]=='*'&&i+1<src.size()&&src[i+1]=='/'){advance();advance();closed=true;break;}advance();}if(!closed)throw Error("Unterminated block comment at "+std::to_string(sl)+":"+std::to_string(sc));continue;}
    int sl=line,sc=col; std::string t;
    if(std::isalpha(static_cast<unsigned char>(c))||c=='_'){while(i<src.size()&&(std::isalnum(static_cast<unsigned char>(src[i]))||src[i]=='_'))t+=advance();}
    else if(std::isdigit(static_cast<unsigned char>(c))){
      while(i<src.size()&&std::isdigit(static_cast<unsigned char>(src[i])))t+=advance();
      if(i+1<src.size()&&src[i]=='.'&&std::isdigit(static_cast<unsigned char>(src[i+1]))){
        t+=advance();
        while(i<src.size()&&std::isdigit(static_cast<unsigned char>(src[i])))t+=advance();
        if(i<src.size()&&(src[i]=='f'||src[i]=='F'||src[i]=='d'||src[i]=='D'))t+=advance();
      }
    }
    else if(c=='"'){advance();bool closed=false;while(i<src.size()){char x=advance();if(x=='"'){closed=true;break;}if(x=='\\'){if(i>=src.size())break;char e=advance();switch(e){case 'n':t+='\n';break;case 't':t+='\t';break;case 'r':t+='\r';break;case '"':t+='"';break;case '\\':t+='\\';break;default:throw Error("Unknown string escape at "+std::to_string(line)+":"+std::to_string(col));}}else t+=x;}if(!closed)throw Error("Unterminated string at "+std::to_string(sl)+":"+std::to_string(sc));t="\x01"+t;}
    else { static const std::vector<std::string> two={"==","!=","<=",">=","&&","||","++","--","+=","-=","*=","/="}; bool matched=false;for(const auto& op:two){if(src.compare(i,op.size(),op)==0){advance();advance();t=op;matched=true;break;}}if(!matched){if(std::string("{}();=+-*/%!<>.[],:").find(c)==std::string::npos)throw Error("Unexpected character at "+std::to_string(sl)+":"+std::to_string(sc));t+=advance();}}
    out.push_back({t,sl,sc});
  }
  out.push_back({"<eof>",line,col});return out;
}

static bool validWindowName(const std::string& name) {
  auto alpha=[](unsigned char ch){return (ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z');};
  auto digit=[](unsigned char ch){return ch>='0'&&ch<='9';};
  if(name.empty()||!alpha((unsigned char)name[0]))return false;
  for(size_t i=1;i<name.size();++i){unsigned char ch=(unsigned char)name[i];if(!alpha(ch)&&!digit(ch)&&ch!='_')return false;}
  return true;
}
static bool validUiAssetPath(const std::string& path) {
  if(path.empty()||path.front()=='/'||path.find('\\')!=std::string::npos)return false;
  size_t start=0;
  while(start<path.size()){
    size_t end=path.find('/',start);
    std::string part=path.substr(start,end==std::string::npos?std::string::npos:end-start);
    if(part.empty()||part=="."||part=="..")return false;
    for(unsigned char ch:part)if(!((ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z')||(ch>='0'&&ch<='9')||ch=='_'||ch=='-'||ch=='.'))return false;
    if(end==std::string::npos)break;
    start=end+1;
  }
  return true;
}

enum class Type : int { Int=0, String=1, Bool=2, IntArray=3, StringArray=4, BoolArray=5, Void=6, Unknown=7, Float=8, Double=9, FloatArray=10, DoubleArray=11, UserBase=100 };
static std::vector<std::string> userTypeNames;
static std::map<std::string,Type> userTypeMap;
static Type registerUserType(const std::string& name){auto f=userTypeMap.find(name);if(f!=userTypeMap.end())return f->second;Type t=(Type)(100+(int)userTypeNames.size());userTypeNames.push_back(name);userTypeMap[name]=t;return t;}
static bool isUserType(Type t){return (int)t>=100&&(int)t<100+(int)userTypeNames.size();}
static std::string typeName(Type t){switch(t){case Type::Int:return"int";case Type::String:return"string";case Type::Bool:return"boolean";case Type::Float:return"float";case Type::Double:return"double";case Type::IntArray:return"int[]";case Type::StringArray:return"string[]";case Type::BoolArray:return"boolean[]";case Type::FloatArray:return"float[]";case Type::DoubleArray:return"double[]";case Type::Void:return"void";default:if(isUserType(t))return userTypeNames[(int)t-100];return"unknown";}}
static bool isArray(Type t){return t==Type::IntArray||t==Type::StringArray||t==Type::BoolArray||t==Type::FloatArray||t==Type::DoubleArray;}
static Type arrayOf(Type t){if(t==Type::Int)return Type::IntArray;if(t==Type::String)return Type::StringArray;if(t==Type::Bool)return Type::BoolArray;if(t==Type::Float)return Type::FloatArray;if(t==Type::Double)return Type::DoubleArray;return Type::Unknown;}
static Type elementOf(Type t){if(t==Type::IntArray)return Type::Int;if(t==Type::StringArray)return Type::String;if(t==Type::BoolArray)return Type::Bool;if(t==Type::FloatArray)return Type::Float;if(t==Type::DoubleArray)return Type::Double;return Type::Unknown;}
struct Expr {
  enum Kind { Integer, Floating, String, Boolean, Variable, This, NewObject, NewArray, FieldAccess, MethodCall, Unary, Binary, ArrayLiteral, Index, Length, Call } kind;
  Token token; int64_t number=0; double real=0.0; bool boolean=false; std::string text; std::unique_ptr<Expr> left,right; std::vector<std::unique_ptr<Expr>> elements; Type inferred=Type::Unknown; std::string resolvedFunction; int resolvedField=-1;
};
struct Stmt {
  enum Kind { Block, Declare, Assign, ArrayAssign, FieldAssign, ExprStatement, Print, ChangeWindow, Return, If, While, DoWhile, For, Foreach, Switch, SuperCall, Break, Continue } kind;
  Token token; std::string name; Type declared=Type::Unknown;
  std::unique_ptr<Expr> expr, condition, incrementExpr;
  std::unique_ptr<Stmt> first, second, third;
  std::vector<std::unique_ptr<Stmt>> children;
  std::vector<std::unique_ptr<Expr>> caseValues;
  std::vector<std::vector<std::unique_ptr<Stmt>>> caseStatements;
  std::vector<bool> caseDefault;
  std::vector<std::unique_ptr<Expr>> arguments; std::string resolvedFunction;
};
struct Parameter { std::string name; Type type=Type::Unknown; };
struct Function { std::string name; std::string symbol; std::string ownerClass; Type returnType=Type::Void; bool isConstructor=false; std::vector<Parameter> params; std::unique_ptr<Stmt> body; };
struct Field { std::string name; Type type=Type::Unknown; };
struct ClassDecl { std::string name; std::string baseClass; std::vector<Field> fields; std::vector<Function> methods; };
struct Program { std::string name; std::vector<ClassDecl> classes; std::vector<Function> functions; };

class Parser {
  std::vector<Token> t; size_t p=0;
  const Token& tok()const{return t[p];} std::string cur()const{return tok().text;}
  bool eat(const std::string& s){if(cur()==s){++p;return true;}return false;}
  Token take(){return t[p++];}
  void need(const std::string& s){if(!eat(s))throw Error("Expected '"+s+"' at "+std::to_string(tok().line)+":"+std::to_string(tok().col));}
  std::unique_ptr<Expr> node(Expr::Kind k,Token tk){auto x=std::make_unique<Expr>();x->kind=k;x->token=std::move(tk);return x;}
  std::unique_ptr<Stmt> stmtNode(Stmt::Kind k,Token tk){auto x=std::make_unique<Stmt>();x->kind=k;x->token=std::move(tk);return x;}
  Type parseType(){Type t;if(eat("int"))t=Type::Int;else if(eat("string"))t=Type::String;else if(eat("boolean"))t=Type::Bool;else if(eat("float"))t=Type::Float;else if(eat("double"))t=Type::Double;else if(eat("void"))t=Type::Void;else{auto f=userTypeMap.find(cur());if(f==userTypeMap.end())throw Error("Unknown type at "+std::to_string(tok().line)+":"+std::to_string(tok().col));t=f->second;take();}if(eat("[")){need("]");t=arrayOf(t);if(t==Type::Unknown)throw Error("Unsupported array element type");}return t;}
  std::unique_ptr<Expr> primary(){Token tk=tok();std::unique_ptr<Expr> x;if(cur().size()&&std::isdigit(static_cast<unsigned char>(cur()[0]))){
      take();
      if(tk.text.find('.')!=std::string::npos){
        x=node(Expr::Floating,tk);
        std::string literal=tk.text;
        char suffix=literal.back();
        if(suffix=='f'||suffix=='F'||suffix=='d'||suffix=='D')literal.pop_back();
        try{x->real=std::stod(literal);if(!std::isfinite(x->real))throw std::runtime_error("non-finite");}
        catch(...){throw Error("Invalid floating-point literal at "+std::to_string(tk.line)+":"+std::to_string(tk.col));}
        x->text=(suffix=='f'||suffix=='F')?"float":"double";
      }else{
        x=node(Expr::Integer,tk);
        try{x->number=std::stoll(tk.text);}catch(...){throw Error("Integer literal out of range at "+std::to_string(tk.line)+":"+std::to_string(tk.col));}
      }
    }else if(cur().size()&&cur()[0]=='\x01'){take();x=node(Expr::String,tk);x->text=tk.text.substr(1);}else if(eat("true")||eat("false")){x=node(Expr::Boolean,tk);x->boolean=tk.text=="true";}else if(eat("(")){x=expression();need(")");}else if(eat("[")){x=node(Expr::ArrayLiteral,tk);if(cur()!="]"){do{x->elements.push_back(expression());}while(eat(","));}need("]");}else if(eat("new")){Token cls=take();if(cls.text=="int"||cls.text=="string"||cls.text=="boolean"||cls.text=="float"||cls.text=="double"){need("[");x=node(Expr::NewArray,tk);x->text=cls.text;x->left=expression();need("]");}else{auto it=userTypeMap.find(cls.text);if(it==userTypeMap.end())throw Error("Unknown class: "+cls.text);x=node(Expr::NewObject,tk);x->text=cls.text;need("(");if(cur()!=")"){do{x->elements.push_back(expression());}while(eat(","));}need(")");}}else if(eat("this")){x=node(Expr::This,tk);x->text="this";}else if(std::isalpha(static_cast<unsigned char>(cur()[0]))||cur()[0]=='_'){take();if(eat("(")){x=node(Expr::Call,tk);x->text=tk.text;if(cur()!=")"){do{x->elements.push_back(expression());}while(eat(","));}need(")");}else{x=node(Expr::Variable,tk);x->text=tk.text;}}else throw Error("Expected expression at "+std::to_string(tok().line)+":"+std::to_string(tok().col));while(true){if(eat("[")){Token it=tok();auto idx=node(Expr::Index,it);idx->left=std::move(x);idx->right=expression();need("]");x=std::move(idx);}else if(eat(".")){Token it=take();if(eat("(")){auto call=node(Expr::MethodCall,it);call->text=it.text;call->left=std::move(x);if(cur()!=")"){do{call->elements.push_back(expression());}while(eat(","));}need(")");x=std::move(call);}else if(it.text=="length"){auto len=node(Expr::Length,it);len->left=std::move(x);x=std::move(len);}else{auto field=node(Expr::FieldAccess,it);field->left=std::move(x);field->text=it.text;x=std::move(field);}}else break;}return x;}
  std::unique_ptr<Expr> unary(){if(cur()=="!"||cur()=="-"){Token tk=take();auto x=node(Expr::Unary,tk);x->text=tk.text;x->left=unary();return x;}return primary();}
  template<class Next> std::unique_ptr<Expr> binary(Next next,const std::vector<std::string>& ops){auto x=(this->*next)();while(std::find(ops.begin(),ops.end(),cur())!=ops.end()){Token tk=take();auto n=node(Expr::Binary,tk);n->text=tk.text;n->left=std::move(x);n->right=(this->*next)();x=std::move(n);}return x;}
  std::unique_ptr<Expr> factor(){return binary(&Parser::unary,{"*","/","%"});}
  std::unique_ptr<Expr> term(){return binary(&Parser::factor,{"+","-"});}
  std::unique_ptr<Expr> compare(){return binary(&Parser::term,{"<",">","<=",">="});}
  std::unique_ptr<Expr> equality(){return binary(&Parser::compare,{"==","!="});}
  std::unique_ptr<Expr> logicalAnd(){return binary(&Parser::equality,{"&&"});}
  std::unique_ptr<Expr> logicalOr(){return binary(&Parser::logicalAnd,{"||"});}
  std::unique_ptr<Expr> expression(){return logicalOr();}
  bool isType(){return cur()=="int"||cur()=="string"||cur()=="boolean"||cur()=="float"||cur()=="double"||cur()=="var"||userTypeMap.count(cur())!=0;}
  std::unique_ptr<Stmt> block(){Token tk=tok();need("{");auto b=stmtNode(Stmt::Block,tk);while(cur()!="}"&&cur()!="<eof>")b->children.push_back(statement());need("}");return b;}
  std::unique_ptr<Stmt> declaration(bool semicolon=true){Token tk=tok();Type ty=Type::Unknown;if(eat("var"))ty=Type::Unknown;else ty=parseType();auto s=stmtNode(Stmt::Declare,tk);s->declared=ty;s->name=take().text;if(s->name=="<eof>")throw Error("Expected variable name");need("=");s->expr=expression();if(semicolon)need(";");return s;}
  std::unique_ptr<Stmt> assignment(bool semicolon=true){
    const bool prefix = cur()=="++" || cur()=="--";
    Token prefixToken;
    if(prefix) prefixToken=take();
    Token target=take();
    auto s=stmtNode(Stmt::Assign,target);
    s->name=target.text;
    if(!prefix && eat("[")){
      s->kind=Stmt::ArrayAssign;
      s->condition=expression();
      need("]");
    }else if(!prefix && eat(".")){
      Token field=take();
      s->kind=Stmt::FieldAssign;
      s->name=field.text;
      auto receiver=node(target.text=="this"?Expr::This:Expr::Variable,target);
      receiver->text=target.text;
      s->condition=std::move(receiver);
    }

    std::string op;
    if(prefix) op=prefixToken.text;
    else if(cur()=="++" || cur()=="--") op=take().text;
    else {
      op=take().text;
      if(op!="=" && op!="+=" && op!="-=" && op!="*=" && op!="/=")
        throw Error("Expected assignment operator at "+std::to_string(tok().line)+":"+std::to_string(tok().col));
    }

    if(op=="++" || op=="--"){
      if(s->kind!=Stmt::Assign)
        throw Error("Increment and decrement currently require a simple variable");
      auto left=node(Expr::Variable,target);
      left->text=target.text;
      auto right=node(Expr::Integer,target);
      right->number=1;
      auto value=node(Expr::Binary,target);
      value->text=op=="++"?"+":"-";
      value->left=std::move(left);
      value->right=std::move(right);
      s->expr=std::move(value);
    }else{
      if(op!="=" && s->kind!=Stmt::Assign)
        throw Error("Compound assignments currently require a simple variable");
      auto rhs=expression();
      if(op=="=") s->expr=std::move(rhs);
      else{
        auto left=node(Expr::Variable,target);
        left->text=target.text;
        auto value=node(Expr::Binary,target);
        value->text=op.substr(0,1);
        value->left=std::move(left);
        value->right=std::move(rhs);
        s->expr=std::move(value);
      }
    }
    if(semicolon) need(";");
    return s;
  }
  bool assignmentAhead()const{
    if(cur()=="++" || cur()=="--") return p+1<t.size();
    if(p+1<t.size()){
      const std::string& next=t[p+1].text;
      if(next=="=" || next=="+=" || next=="-=" || next=="*=" || next=="/=" || next=="++" || next=="--") return true;
      if(next==".") return p+3<t.size() && t[p+3].text=="=";
      if(next=="["){
        int depth=0;
        for(size_t q=p+1;q<t.size();++q){
          if(t[q].text=="[") ++depth;
          else if(t[q].text=="]"){
            --depth;
            if(depth==0) return q+1<t.size() && t[q+1].text=="=";
          }
        }
      }
    }
    return false;
  }
  std::unique_ptr<Stmt> statement(){Token tk=tok();if(cur()=="++"||cur()=="--")return assignment();if(eat("super")){auto s=stmtNode(Stmt::SuperCall,tk);need("(");if(cur()!=")"){do{s->arguments.push_back(expression());}while(eat(","));}need(")");need(";");return s;}if(eat("change")){auto s=stmtNode(Stmt::ChangeWindow,tk);need("window");s->expr=expression();need(";");return s;}if(cur()=="{")return block();if(isType())return declaration();if(cur()=="AL"&&p+2<t.size()&&t[p+1].text=="."&&t[p+2].text=="print"){take();auto s=stmtNode(Stmt::Print,tk);need(".");need("print");need("(");s->expr=expression();need(")");need(";");return s;}if(eat("return")){auto s=stmtNode(Stmt::Return,tk);if(!eat(";")){s->expr=expression();need(";");}return s;}if(eat("break")){auto s=stmtNode(Stmt::Break,tk);need(";");return s;}if(eat("continue")){auto s=stmtNode(Stmt::Continue,tk);need(";");return s;}if(eat("if")){auto s=stmtNode(Stmt::If,tk);need("(");s->condition=expression();need(")");s->first=block();if(eat("else")){if(cur()=="if")s->second=statement();else s->second=block();}return s;}if(eat("while")){auto s=stmtNode(Stmt::While,tk);need("(");s->condition=expression();need(")");s->first=block();return s;}if(eat("do")){auto s=stmtNode(Stmt::DoWhile,tk);s->first=block();need("while");need("(");s->condition=expression();need(")");need(";");return s;}if(eat("for")){auto s=stmtNode(Stmt::For,tk);need("(");if(isType())s->first=declaration(false);else s->first=assignment(false);need(";");s->condition=expression();need(";");s->second=assignment(false);need(")");s->third=block();return s;}if(eat("foreach")){auto s=stmtNode(Stmt::Foreach,tk);need("(");if(eat("var"))s->declared=Type::Unknown;else s->declared=parseType();s->name=take().text;if(s->name=="<eof>")throw Error("Expected foreach variable name");need(":");s->expr=expression();need(")");s->first=block();return s;}if(eat("switch")){auto s=stmtNode(Stmt::Switch,tk);need("(");s->expr=expression();need(")");need("{");bool sawDefault=false;while(cur()!="}"&&cur()!="<eof>"){bool isDefault=eat("default");std::unique_ptr<Expr> value;if(!isDefault){need("case");value=expression();}else{if(sawDefault)throw Error("Duplicate default label");sawDefault=true;}need(":");std::vector<std::unique_ptr<Stmt>> body;while(cur()!="case"&&cur()!="default"&&cur()!="}"&&cur()!="<eof>")body.push_back(statement());s->caseValues.push_back(std::move(value));s->caseStatements.push_back(std::move(body));s->caseDefault.push_back(isDefault);}need("}");return s;}if(std::isalpha(static_cast<unsigned char>(cur()[0]))||cur()[0]=='_'){if(assignmentAhead())return assignment();auto s=stmtNode(Stmt::ExprStatement,tk);s->expr=expression();need(";");return s;}throw Error("Unsupported statement at "+std::to_string(tok().line)+":"+std::to_string(tok().col));}
public:
  explicit Parser(const std::string& src):t(lex(src)){}
  Function parseFunction(const std::string& owner){while(cur()=="public"||cur()=="private"||cur()=="protected"||cur()=="static")take();Function fn;fn.returnType=parseType();fn.name=take().text;fn.ownerClass=owner;if(fn.name=="<eof>")throw Error("Expected function name");need("(");if(cur()!=")"){do{Type pt=parseType();if(pt==Type::Void)throw Error("Function parameter cannot have type void");Parameter param;param.type=pt;param.name=take().text;if(param.name=="<eof>")throw Error("Expected parameter name");fn.params.push_back(std::move(param));}while(eat(","));}need(")");fn.body=block();return fn;}
  ClassDecl parseClass(){need("class");ClassDecl cls;cls.name=take().text;if(userTypeMap.find(cls.name)==userTypeMap.end())registerUserType(cls.name);if(eat("extends")){cls.baseClass=take().text;if(userTypeMap.find(cls.baseClass)==userTypeMap.end())throw Error("Unknown base class: "+cls.baseClass);if(cls.baseClass==cls.name)throw Error("A class cannot extend itself");}need("{");while(cur()!="}"&&cur()!="<eof>"){while(cur()=="public"||cur()=="private"||cur()=="protected"||cur()=="static")take();if(cur()==cls.name&&p+1<t.size()&&t[p+1].text=="("){take();Function ctor;ctor.ownerClass=cls.name;ctor.name="$ctor";ctor.returnType=Type::Void;ctor.isConstructor=true;need("(");if(cur()!=")"){do{Type pt=parseType();if(pt==Type::Void)throw Error("Constructor parameter cannot have type void");Parameter param;param.type=pt;param.name=take().text;ctor.params.push_back(std::move(param));}while(eat(","));}need(")");ctor.body=block();cls.methods.push_back(std::move(ctor));continue;}Type ty=parseType();Token name=take();if(name.text=="<eof>")throw Error("Expected class member name");if(eat("(")){Function fn;fn.ownerClass=cls.name;fn.name=name.text;fn.returnType=ty;if(cur()!=")"){do{Type pt=parseType();if(pt==Type::Void)throw Error("Function parameter cannot have type void");Parameter param;param.type=pt;param.name=take().text;fn.params.push_back(std::move(param));}while(eat(","));}need(")");fn.body=block();cls.methods.push_back(std::move(fn));}else{if(ty==Type::Void)throw Error("Class field cannot have type void");need(";");for(const auto& field:cls.fields)if(field.name==name.text)throw Error("Duplicate field: "+name.text);cls.fields.push_back({name.text,ty});}}need("}");if(std::none_of(cls.methods.begin(),cls.methods.end(),[](const Function& fn){return fn.isConstructor;})){Function ctor;ctor.name="$ctor";ctor.ownerClass=cls.name;ctor.returnType=Type::Void;ctor.isConstructor=true;ctor.body=stmtNode(Stmt::Block,tok());cls.methods.push_back(std::move(ctor));}return cls;}
  Program parse(){if(!(eat("room")||eat("Room")||eat("class")))throw Error("Program must start with room");Program out;out.name=take().text;need("{");userTypeNames.clear();userTypeMap.clear();for(size_t q=p;q+1<t.size();++q)if(t[q].text=="class"&&t[q+1].text!="<eof>")registerUserType(t[q+1].text);while(cur()!="}"&&cur()!="<eof>"){if(cur()=="class")out.classes.push_back(parseClass());else out.functions.push_back(parseFunction(""));}need("}");if(cur()!="<eof>")throw Error("Unexpected token after program end: "+cur());auto mainIt=std::find_if(out.functions.begin(),out.functions.end(),[](const Function& fn){return fn.name=="main";});if(mainIt==out.functions.end())throw Error("Program must declare main()");if(mainIt!=out.functions.begin())std::iter_swap(out.functions.begin(),mainIt);return out;}
};

class SemanticAnalyzer {
  struct Signature { Type result=Type::Void; std::vector<Type> params; std::string ownerClass; std::string symbol; };
  struct ClassInfo { Type type=Type::Unknown; Type baseType=Type::Unknown; std::map<std::string,int> fieldSlots; std::vector<Type> fieldTypes; std::string baseClassName; std::map<std::string,std::vector<Signature>> methods; std::vector<Signature> constructors; bool hasConstructor=false; };
  std::map<std::string,Signature> signatures;
  std::map<std::string,std::vector<Signature>> functionOverloads;
  std::map<std::string,ClassInfo> classes;
  std::vector<std::map<std::string,Type>> scopes;
  Type currentReturn=Type::Void;
  std::string currentClass;
  bool currentConstructor=false; const Stmt* allowedSuperNode=nullptr;
  int loopDepth=0;
  int breakDepth=0;
  void push(){scopes.emplace_back();}
  void pop(){scopes.pop_back();}
  void declare(const std::string& n,Type t){auto& scope=scopes.back();if(scope.count(n))throw Error("Duplicate variable in scope: "+n);scope[n]=t;}
  Type lookup(const std::string& n){for(auto i=scopes.rbegin();i!=scopes.rend();++i){auto f=i->find(n);if(f!=i->end())return f->second;}throw Error("Unknown variable: "+n);}
  ClassInfo& classFor(Type t){for(auto& item:classes)if(item.second.type==t)return item.second;throw Error("Expected a class object, got "+typeName(t));}
  bool isAssignable(Type actual,Type expected)const{
    if(actual==expected)return true;
    if(!isUserType(actual)||!isUserType(expected))return false;
    for(const auto& item:classes)if(item.second.type==actual){Type base=item.second.baseType;while(base!=Type::Unknown){if(base==expected)return true;bool found=false;for(const auto& parent:classes)if(parent.second.type==base){base=parent.second.baseType;found=true;break;}if(!found)break;}return false;}
    return false;
  }
  Type checkExpr(Expr& e){
    switch(e.kind){
      case Expr::Integer:e.inferred=Type::Int;break;
      case Expr::Floating:e.inferred=e.text=="float"?Type::Float:Type::Double;break;
      case Expr::String:e.inferred=Type::String;break;
      case Expr::Boolean:e.inferred=Type::Bool;break;
      case Expr::Variable:e.inferred=lookup(e.text);break;
      case Expr::This:if(currentClass.empty())throw Error("'this' can only be used inside an instance method");e.inferred=classes.at(currentClass).type;break;
      case Expr::NewObject:{auto it=classes.find(e.text);if(it==classes.end())throw Error("Unknown class: "+e.text);std::vector<Type> actual;for(auto& arg:e.elements)actual.push_back(checkExpr(*arg));const Signature* best=nullptr;int bestScore=-1;bool ambiguous=false;for(const auto& candidate:it->second.constructors){if(candidate.params.size()!=actual.size())continue;bool viable=true;int score=0;for(size_t i=0;i<actual.size();++i){if(!isAssignable(actual[i],candidate.params[i])){viable=false;break;}if(actual[i]==candidate.params[i])++score;}if(viable&&score>bestScore){best=&candidate;bestScore=score;ambiguous=false;}else if(viable&&score==bestScore){ambiguous=true;}}if(!best)throw Error("No matching constructor for class: "+e.text);if(ambiguous)throw Error("Ambiguous constructor for class: "+e.text);e.resolvedFunction=best->symbol;e.inferred=it->second.type;break;}
      case Expr::FieldAccess:{Type objectType=checkExpr(*e.left);ClassInfo& cls=classFor(objectType);auto it=cls.fieldSlots.find(e.text);if(it==cls.fieldSlots.end())throw Error("Unknown field '"+e.text+"' on "+typeName(objectType));e.resolvedField=it->second;e.inferred=cls.fieldTypes[(size_t)it->second];break;}
      case Expr::MethodCall:{
        if(e.left->kind==Expr::Variable&&e.left->text=="UI"){
          std::vector<Type> actual;for(auto& arg:e.elements)actual.push_back(checkExpr(*arg));
          auto require=[&](size_t count){if(actual.size()!=count)throw Error("UI."+e.text+" expects "+std::to_string(count)+" arguments");};
          auto stringAt=[&](size_t n){if(actual[n]!=Type::String)throw Error("UI."+e.text+" argument "+std::to_string(n+1)+" must be string");};
          if(e.text=="screen"||e.text=="game"){require(1);stringAt(0);e.inferred=Type::Void;}
          else if(e.text=="text"){require(2);stringAt(0);stringAt(1);e.inferred=Type::Void;}
          else if(e.text=="textAt"){require(6);stringAt(0);stringAt(1);for(size_t n=2;n<6;++n)if(actual[n]!=Type::Int)throw Error("UI.textAt x, y, size and color must be int");e.inferred=Type::Void;}
          else if(e.text=="sprite"){require(6);stringAt(0);stringAt(1);for(size_t n=2;n<6;++n)if(actual[n]!=Type::Int)throw Error("UI.sprite x, y, width and height must be int");e.inferred=Type::Void;}
          else if(e.text=="setVelocityY"){require(2);stringAt(0);if(actual[1]!=Type::Double)throw Error("UI.setVelocityY velocity must be double");e.inferred=Type::Void;}
          else if(e.text=="physicsStep"){require(3);stringAt(0);if(actual[1]!=Type::Double||actual[2]!=Type::Double)throw Error("UI.physicsStep gravity and deltaSeconds must be double");e.inferred=Type::Void;}
          else if(e.text=="button"){
            require(3);stringAt(0);stringAt(1);stringAt(2);
            if(e.elements[2]->kind!=Expr::String)throw Error("UI.button callback must be a string literal naming an AL function");
            auto callback=functionOverloads.find(e.elements[2]->text);
            if(callback==functionOverloads.end()||std::none_of(callback->second.begin(),callback->second.end(),[](const Signature& sig){return sig.result==Type::Void&&sig.params.size()==1&&sig.params[0]==Type::String;}))
              throw Error("UI.button callback must name a void function with one string parameter: "+e.elements[2]->text);
            e.inferred=Type::Void;
          }
          else if(e.text=="rect"){require(6);stringAt(0);for(size_t n=1;n<6;++n)if(actual[n]!=Type::Int)throw Error("UI.rect coordinates, size and color must be int");e.inferred=Type::Void;}
          else if(e.text=="circle"){require(5);stringAt(0);for(size_t n=1;n<5;++n)if(actual[n]!=Type::Int)throw Error("UI.circle coordinates, radius and color must be int");e.inferred=Type::Void;}
          else if(e.text=="line"){require(6);stringAt(0);for(size_t n=1;n<6;++n)if(actual[n]!=Type::Int)throw Error("UI.line coordinates and color must be int");e.inferred=Type::Void;}
          else if(e.text=="remove"){require(1);stringAt(0);e.inferred=Type::Void;}
          else if(e.text=="setText"){require(2);stringAt(0);if(actual[1]!=Type::String&&actual[1]!=Type::Int)throw Error("UI.setText value must be string or int");e.inferred=Type::Void;}
          else if(e.text=="setInt"){require(2);stringAt(0);if(actual[1]!=Type::Int)throw Error("UI.setInt value must be int");e.inferred=Type::Void;}
          else if(e.text=="getInt"){require(2);stringAt(0);if(actual[1]!=Type::Int)throw Error("UI.getInt default must be int");e.inferred=Type::Int;}
          else if(e.text=="touchArea"){
            require(6);stringAt(0);for(size_t n=1;n<5;++n)if(actual[n]!=Type::Int)throw Error("UI.touchArea coordinates and size must be int");stringAt(5);
            if(e.elements[5]->kind!=Expr::String)throw Error("UI.touchArea callback must be a string literal naming an AL function");
            auto callback=functionOverloads.find(e.elements[5]->text);
            if(callback==functionOverloads.end()||std::none_of(callback->second.begin(),callback->second.end(),[](const Signature& sig){return sig.result==Type::Void&&sig.params.size()==1&&sig.params[0]==Type::String;}))throw Error("UI.touchArea callback must name a void function with one string parameter: "+e.elements[5]->text);
            e.inferred=Type::Void;
          }
          else if(e.text=="frameLoop"){
            require(2);stringAt(0);if(actual[1]!=Type::Int)throw Error("UI.frameLoop FPS must be int");
            if(e.elements[0]->kind!=Expr::String)throw Error("UI.frameLoop callback must be a string literal naming an AL function");
            auto callback=functionOverloads.find(e.elements[0]->text);
            if(callback==functionOverloads.end()||std::none_of(callback->second.begin(),callback->second.end(),[](const Signature& sig){return sig.result==Type::Void&&sig.params.size()==1&&sig.params[0]==Type::String;}))throw Error("UI.frameLoop callback must name a void function with one string parameter: "+e.elements[0]->text);
            if(e.elements[1]->kind==Expr::Integer&&(e.elements[1]->number<1||e.elements[1]->number>60))throw Error("UI.frameLoop FPS must be between 1 and 60");
            e.inferred=Type::Void;
          }
          else if(e.text=="stopLoop"){require(0);e.inferred=Type::Void;}
          else if(e.text=="collides"){require(2);stringAt(0);stringAt(1);e.inferred=Type::Bool;}
          else if(e.text=="clear"){require(0);e.inferred=Type::Void;}
          else throw Error("Unknown AL UI API: UI."+e.text);
          e.resolvedFunction="UI."+e.text;break;
        }
        const bool alNamespace = e.left->kind==Expr::FieldAccess
          && e.left->left && e.left->left->kind==Expr::Variable
          && e.left->left->text=="AL";
        if(alNamespace) {
          const std::string module=e.left->text;
          std::vector<Type> actual;for(auto& arg:e.elements)actual.push_back(checkExpr(*arg));
          auto require=[&](size_t count){if(actual.size()!=count)throw Error("AL."+module+"."+e.text+" expects "+std::to_string(count)+" arguments");};
          auto numeric=[](Type value){return value==Type::Int||value==Type::Float||value==Type::Double;};
          auto stringAt=[&](size_t n){if(actual[n]!=Type::String)throw Error("AL."+module+"."+e.text+" argument "+std::to_string(n+1)+" must be string");};
          auto intAt=[&](size_t n){if(actual[n]!=Type::Int)throw Error("AL."+module+"."+e.text+" argument "+std::to_string(n+1)+" must be int");};
          if(module=="Core") {
            if(e.text=="version"){require(0);e.inferred=Type::String;}
            else if(e.text=="toString"){require(1);if(actual[0]!=Type::Int&&actual[0]!=Type::String&&actual[0]!=Type::Bool&&actual[0]!=Type::Float&&actual[0]!=Type::Double)throw Error("AL.Core.toString requires a scalar value");e.inferred=Type::String;}
            else if(e.text=="assert"){require(2);if(actual[0]!=Type::Bool||actual[1]!=Type::String)throw Error("AL.Core.assert requires (boolean, string)");e.inferred=Type::Void;}
            else throw Error("Unknown AL.Core API: "+e.text);
          } else if(module=="Math") {
            if(e.text=="abs"){require(1);if(!numeric(actual[0]))throw Error("AL.Math.abs requires int, float or double");e.inferred=actual[0];}
            else if(e.text=="min"||e.text=="max"){require(2);if(actual[0]!=actual[1]||!numeric(actual[0]))throw Error("AL.Math."+e.text+" requires two matching numeric types");e.inferred=actual[0];}
            else if(e.text=="clamp"){require(3);if(actual[0]!=actual[1]||actual[0]!=actual[2]||!numeric(actual[0]))throw Error("AL.Math.clamp requires three matching numeric types");e.inferred=actual[0];}
            else if(e.text=="sign"){require(1);if(!numeric(actual[0]))throw Error("AL.Math.sign requires a numeric value");e.inferred=Type::Int;}
            else if(e.text=="sqrt"||e.text=="pow"||e.text=="floor"||e.text=="ceil"||e.text=="round"||e.text=="sin"||e.text=="cos"||e.text=="tan"||e.text=="asin"||e.text=="acos"||e.text=="atan"||e.text=="log"||e.text=="log10"||e.text=="exp"||e.text=="radians"||e.text=="degrees") {
              require(e.text=="pow"?2:1);for(Type t:actual)if(t!=Type::Double)throw Error("AL.Math."+e.text+" requires double argument(s)");e.inferred=(e.text=="floor"||e.text=="ceil"||e.text=="round")?Type::Int:Type::Double;
            } else if(e.text=="atan2"||e.text=="hypot"){require(2);if(actual[0]!=Type::Double||actual[1]!=Type::Double)throw Error("AL.Math."+e.text+" requires two doubles");e.inferred=Type::Double;}
            else if(e.text=="lerp"){require(3);for(Type t:actual)if(t!=Type::Double)throw Error("AL.Math.lerp requires three doubles");e.inferred=Type::Double;}
            else throw Error("Unknown AL.Math API: "+e.text);
          } else if(module=="String") {
            if(e.text=="length"){require(1);stringAt(0);e.inferred=Type::Int;}
            else if(e.text=="upper"||e.text=="lower"||e.text=="trim"||e.text=="repeat"){require(e.text=="repeat"?2:1);stringAt(0);if(e.text=="repeat")intAt(1);e.inferred=Type::String;}
            else if(e.text=="isEmpty"){require(1);stringAt(0);e.inferred=Type::Bool;}
            else if(e.text=="contains"||e.text=="startsWith"||e.text=="endsWith"||e.text=="indexOf"||e.text=="lastIndexOf"){require(2);stringAt(0);stringAt(1);e.inferred=(e.text=="contains"||e.text=="startsWith"||e.text=="endsWith")?Type::Bool:Type::Int;}
            else if(e.text=="replace"){require(3);stringAt(0);stringAt(1);stringAt(2);e.inferred=Type::String;}
            else throw Error("Unknown AL.String API: "+e.text);
          } else if(module=="Collections") {
            if(e.text=="size"||e.text=="copy"){require(1);if(!isArray(actual[0]))throw Error("AL.Collections."+e.text+" requires a primitive array");e.inferred=e.text=="size"?Type::Int:actual[0];}
            else if(e.text=="contains"||e.text=="indexOf"||e.text=="append"){require(2);if(!isArray(actual[0])||elementOf(actual[0])!=actual[1])throw Error("AL.Collections."+e.text+" requires an array and a matching element");e.inferred=e.text=="append"?actual[0]:(e.text=="contains"?Type::Bool:Type::Int);}
            else if(e.text=="removeAt"){require(2);if(!isArray(actual[0]))throw Error("AL.Collections.removeAt requires an array");intAt(1);e.inferred=actual[0];}
            else if(e.text=="set"){require(3);if(!isArray(actual[0])||actual[1]!=Type::Int||elementOf(actual[0])!=actual[2])throw Error("AL.Collections.set requires (array, int index, matching element)");e.inferred=Type::Void;}
            else if(e.text=="clear"){require(1);if(!isArray(actual[0]))throw Error("AL.Collections.clear requires an array");e.inferred=actual[0];}
            else throw Error("Unknown AL.Collections API: "+e.text);
          } else if(module=="Files") {
            if(e.text=="exists"||e.text=="readText"||e.text=="size"||e.text=="delete"){require(1);stringAt(0);e.inferred=e.text=="exists"||e.text=="delete"?Type::Bool:(e.text=="readText"?Type::String:Type::Int);}
            else if(e.text=="writeText"||e.text=="appendText"){require(2);stringAt(0);stringAt(1);e.inferred=Type::Bool;}
            else throw Error("Unknown AL.Files API: "+e.text);
          } else if(module=="System") {
            if(e.text=="platform"||e.text=="uptimeMillis"){require(0);e.inferred=e.text=="platform"?Type::String:Type::Int;}
            else if(e.text=="randomInt"){require(2);intAt(0);intAt(1);e.inferred=Type::Int;}
            else throw Error("Unknown AL.System API: "+e.text);
          } else if(module=="Network") {
            if(e.text=="resolve"){require(1);stringAt(0);e.inferred=Type::String;}
            else if(e.text=="canConnect"){require(3);stringAt(0);intAt(1);intAt(2);e.inferred=Type::Bool;}
            else throw Error("Unknown AL.Network API: "+e.text);
          } else if(module=="Database") {
            if(e.text=="put"){require(3);stringAt(0);stringAt(1);stringAt(2);e.inferred=Type::Bool;}
            else if(e.text=="get"){require(3);stringAt(0);stringAt(1);stringAt(2);e.inferred=Type::String;}
            else if(e.text=="contains"||e.text=="remove"){require(2);stringAt(0);stringAt(1);e.inferred=Type::Bool;}
            else throw Error("Unknown AL.Database API: "+e.text);
          } else if(module=="Audio") {
            if(e.text=="isSupported"){require(0);e.inferred=Type::Bool;}
            else throw Error("AL.Audio playback is not implemented by this runtime build");
          } else if(module=="UI"||module=="Graphics"||module=="Game") {
            auto validString=[&](size_t n){return n<actual.size()&&actual[n]==Type::String;};
            bool ok=false;
            if(module=="UI") {
              if(e.text=="screen"){require(1);ok=validString(0);}
              else if(e.text=="text"||e.text=="setText"){require(2);ok=validString(0)&&(actual[1]==Type::String||(e.text=="setText"&&actual[1]==Type::Int));}
              else if(e.text=="button"){require(3);ok=validString(0)&&validString(1)&&validString(2);}
              else if(e.text=="setInt"||e.text=="getInt"){require(2);ok=validString(0)&&actual[1]==Type::Int;}
              else if(e.text=="remove"){require(1);ok=validString(0);}
              else if(e.text=="clear"){require(0);ok=true;}
            } else if(module=="Graphics") {
              if(e.text=="textAt"){require(6);ok=validString(0)&&validString(1)&&std::all_of(actual.begin()+2,actual.end(),[](Type t){return t==Type::Int;});}
              else if(e.text=="sprite"){require(6);ok=validString(0)&&validString(1)&&std::all_of(actual.begin()+2,actual.end(),[](Type t){return t==Type::Int;});} else if(e.text=="rect"||e.text=="line"){require(6);ok=validString(0)&&std::all_of(actual.begin()+1,actual.end(),[](Type t){return t==Type::Int;});}
              else if(e.text=="circle"){require(5);ok=validString(0)&&std::all_of(actual.begin()+1,actual.end(),[](Type t){return t==Type::Int;});}
              else if(e.text=="clear"){require(0);ok=true;}
            } else {
              if(e.text=="game"){require(1);ok=validString(0);}
              else if(e.text=="touchArea"){require(6);ok=validString(0)&&std::all_of(actual.begin()+1,actual.begin()+5,[](Type t){return t==Type::Int;})&&validString(5);}
              else if(e.text=="frameLoop"){require(2);ok=validString(0)&&actual[1]==Type::Int;}
              else if(e.text=="stopLoop"){require(0);ok=true;}
              else if(e.text=="collides"){require(2);ok=validString(0)&&validString(1);}
              else if(e.text=="setVelocityY"){require(2);ok=validString(0)&&actual[1]==Type::Double;}
              else if(e.text=="physicsStep"){require(3);ok=validString(0)&&actual[1]==Type::Double&&actual[2]==Type::Double;}
              else if(e.text=="clear"){require(0);ok=true;}
            }
            if(!ok)throw Error("Unknown or invalid AL."+module+" API: "+e.text);
            e.resolvedFunction="UI."+e.text;e.inferred=(e.text=="getInt"||e.text=="collides")?Type::Int:Type::Void;
            if(e.text=="getInt"||e.text=="collides")e.inferred=Type::Bool;
            if(e.text=="getInt")e.inferred=Type::Int;
            if(e.text=="collides")e.inferred=Type::Bool;
            break;
          } else throw Error("Unknown AL module: "+module);
          e.resolvedFunction="AL."+module+"."+e.text;break;
        }
        Type objectType=checkExpr(*e.left);ClassInfo& cls=classFor(objectType);auto it=cls.methods.find(e.text);if(it==cls.methods.end())throw Error("Unknown method '"+e.text+"' on "+typeName(objectType));std::vector<Type> actual;for(auto& arg:e.elements)actual.push_back(checkExpr(*arg));const Signature* best=nullptr;int bestScore=-1;bool ambiguous=false;for(const auto& candidate:it->second){if(candidate.params.size()!=actual.size())continue;bool viable=true;int score=0;for(size_t i=0;i<actual.size();++i){if(!isAssignable(actual[i],candidate.params[i])){viable=false;break;}if(actual[i]==candidate.params[i])++score;}if(viable&&score>bestScore){best=&candidate;bestScore=score;ambiguous=false;}else if(viable&&score==bestScore){ambiguous=true;}}if(!best)throw Error("No matching overload for method: "+e.text);if(ambiguous)throw Error("Ambiguous overload for method: "+e.text);e.resolvedFunction=best->symbol;e.inferred=best->result;break;}
      case Expr::Call:{if(e.text=="main")throw Error("main() cannot be called as a normal function");auto found=functionOverloads.find(e.text);if(found==functionOverloads.end())throw Error("Unknown function: "+e.text);std::vector<Type> actual;for(auto& arg:e.elements)actual.push_back(checkExpr(*arg));const Signature* best=nullptr;int bestScore=-1;bool ambiguous=false;for(const auto& candidate:found->second){if(candidate.params.size()!=actual.size())continue;bool viable=true;int score=0;for(size_t i=0;i<actual.size();++i){if(!isAssignable(actual[i],candidate.params[i])){viable=false;break;}if(actual[i]==candidate.params[i])++score;}if(viable&&score>bestScore){best=&candidate;bestScore=score;ambiguous=false;}else if(viable&&score==bestScore){ambiguous=true;}}if(!best)throw Error("No matching overload for function: "+e.text);if(ambiguous)throw Error("Ambiguous overload for function: "+e.text);e.resolvedFunction=best->symbol;e.inferred=best->result;break;}
      case Expr::ArrayLiteral:{if(e.elements.empty())throw Error("An array literal must contain at least one element so its type can be inferred");Type item=checkExpr(*e.elements[0]);if(item!=Type::Int&&item!=Type::String&&item!=Type::Bool&&item!=Type::Float&&item!=Type::Double)throw Error("Array elements must have one supported scalar type");for(size_t i=1;i<e.elements.size();++i)if(checkExpr(*e.elements[i])!=item)throw Error("Array literal elements must all have the same type");e.inferred=arrayOf(item);break;}
      case Expr::NewArray:{Type item=e.text=="int"?Type::Int:e.text=="string"?Type::String:e.text=="float"?Type::Float:e.text=="double"?Type::Double:Type::Bool;if(checkExpr(*e.left)!=Type::Int)throw Error("Array length must be int");e.inferred=arrayOf(item);break;}
      case Expr::Index:{Type base=checkExpr(*e.left);if(!isArray(base))throw Error("Indexing requires an array");if(checkExpr(*e.right)!=Type::Int)throw Error("Array index must be int");e.inferred=elementOf(base);break;}
      case Expr::Length:{Type base=checkExpr(*e.left);if(!isArray(base))throw Error(".length requires an array");e.inferred=Type::Int;break;}
      case Expr::Unary:{Type x=checkExpr(*e.left);if(e.text=="-"&&x!=Type::Int&&x!=Type::Float&&x!=Type::Double)throw Error("Unary '-' requires numeric type");if(e.text=="!"&&x!=Type::Bool)throw Error("Unary '!' requires boolean");e.inferred=e.text=="-"?x:Type::Bool;break;}
      case Expr::Binary:{Type x=checkExpr(*e.left),y=checkExpr(*e.right);const auto& op=e.text;if(op=="+"&&x==Type::String&&y==Type::String)e.inferred=Type::String;else if(op=="+"||op=="-"||op=="*"||op=="/"||op=="%"){if(x!=y||(x!=Type::Int&&x!=Type::Float&&x!=Type::Double))throw Error("Operator '"+op+"' requires matching numeric operand types");e.inferred=x;}else if(op=="<"||op==">"||op=="<="||op==">="){if(x!=y||(x!=Type::Int&&x!=Type::Float&&x!=Type::Double))throw Error("Comparison '"+op+"' requires matching numeric operand types");e.inferred=Type::Bool;}else if(op=="=="||op=="!="){if(x!=y&&!(isAssignable(x,y)||isAssignable(y,x)))throw Error("Equality operands must have compatible types");e.inferred=Type::Bool;}else if(op=="&&"||op=="||"){if(x!=Type::Bool||y!=Type::Bool)throw Error("Logical operator requires boolean operands");e.inferred=Type::Bool;}else throw Error("Unsupported operator: "+op);break;}
    }
    return e.inferred;
  }
  void checkStmt(Stmt& s){
    switch(s.kind){
      case Stmt::Block:push();for(auto& child:s.children)checkStmt(*child);pop();break;
      case Stmt::Declare:{Type rhs=checkExpr(*s.expr);Type actual=s.declared==Type::Unknown?rhs:s.declared;if(!isAssignable(rhs,actual))throw Error("Cannot assign "+typeName(rhs)+" to "+typeName(actual)+" variable '"+s.name+"'");declare(s.name,actual);break;}
      case Stmt::Assign:{Type lhs=lookup(s.name),rhs=checkExpr(*s.expr);if(!isAssignable(rhs,lhs))throw Error("Cannot assign "+typeName(rhs)+" to "+typeName(lhs)+" variable '"+s.name+"'");break;}
      case Stmt::ArrayAssign:{Type arr=lookup(s.name);if(!isArray(arr))throw Error("Indexed assignment requires an array variable: "+s.name);if(checkExpr(*s.condition)!=Type::Int)throw Error("Array index must be int");Type rhs=checkExpr(*s.expr);if(rhs!=elementOf(arr))throw Error("Cannot store "+typeName(rhs)+" in "+typeName(arr));break;}
      case Stmt::FieldAssign:{Type objectType=checkExpr(*s.condition);ClassInfo& cls=classFor(objectType);auto it=cls.fieldSlots.find(s.name);if(it==cls.fieldSlots.end())throw Error("Unknown field '"+s.name+"' on "+typeName(objectType));Type expected=cls.fieldTypes[(size_t)it->second],actual=checkExpr(*s.expr);if(!isAssignable(actual,expected))throw Error("Cannot assign "+typeName(actual)+" to field "+s.name+" of type "+typeName(expected));s.incrementExpr=std::make_unique<Expr>();s.incrementExpr->number=it->second;break;}
      case Stmt::ExprStatement:checkExpr(*s.expr);break;
      case Stmt::Print:if(checkExpr(*s.expr)==Type::Void)throw Error("Cannot print a void function result");break;
      case Stmt::ChangeWindow:if(s.expr->kind!=Expr::String)throw Error("change window requires a quoted window name");if(!validWindowName(s.expr->text))throw Error("window name must match [A-Za-z][A-Za-z0-9_]*");break;
      case Stmt::Return:{if(currentReturn==Type::Void){if(s.expr)throw Error("Void function cannot return a value");}else{if(!s.expr)throw Error("Non-void function must return a value");Type actual=checkExpr(*s.expr);if(!isAssignable(actual,currentReturn))throw Error("Return type mismatch: expected "+typeName(currentReturn)+", got "+typeName(actual));}break;}
      case Stmt::If:if(checkExpr(*s.condition)!=Type::Bool)throw Error("if condition must be boolean");checkStmt(*s.first);if(s.second)checkStmt(*s.second);break;
      case Stmt::While:if(checkExpr(*s.condition)!=Type::Bool)throw Error("while condition must be boolean");++loopDepth;++breakDepth;checkStmt(*s.first);--breakDepth;--loopDepth;break;
      case Stmt::DoWhile:++loopDepth;++breakDepth;checkStmt(*s.first);--breakDepth;--loopDepth;if(checkExpr(*s.condition)!=Type::Bool)throw Error("do-while condition must be boolean");break;
      case Stmt::For:push();checkStmt(*s.first);if(checkExpr(*s.condition)!=Type::Bool)throw Error("for condition must be boolean");++loopDepth;++breakDepth;checkStmt(*s.third);--breakDepth;--loopDepth;checkStmt(*s.second);pop();break;
      case Stmt::Foreach:{Type arrayType=checkExpr(*s.expr);if(!isArray(arrayType))throw Error("foreach requires an array expression");Type itemType=elementOf(arrayType);Type declared=s.declared==Type::Unknown?itemType:s.declared;if(declared!=itemType)throw Error("foreach variable type "+typeName(declared)+" does not match array element type "+typeName(itemType));push();declare(s.name,declared);++loopDepth;++breakDepth;checkStmt(*s.first);--breakDepth;--loopDepth;pop();break;}case Stmt::Switch:{Type switchType=checkExpr(*s.expr);if(switchType!=Type::Int&&switchType!=Type::String&&switchType!=Type::Bool)throw Error("switch supports int, string or boolean values");bool defaultSeen=false;++breakDepth;for(size_t i=0;i<s.caseValues.size();++i){if(s.caseDefault[i]){if(defaultSeen)throw Error("Duplicate default label");defaultSeen=true;}else if(checkExpr(*s.caseValues[i])!=switchType)throw Error("switch case type must match switch expression");push();for(auto& child:s.caseStatements[i])checkStmt(*child);pop();}--breakDepth;break;}
      case Stmt::SuperCall:{if(!currentConstructor||&s!=allowedSuperNode)throw Error("super(arguments) must be the first statement of a derived-class constructor");allowedSuperNode=nullptr;const auto& current=classes.at(currentClass);if(current.baseClassName.empty())throw Error("A class without a base class cannot call super()");std::vector<Type> actual;for(auto& arg:s.arguments)actual.push_back(checkExpr(*arg));const auto& candidates=classes.at(current.baseClassName).constructors;const Signature* best=nullptr;int bestScore=-1;bool ambiguous=false;for(const auto& candidate:candidates){if(candidate.params.size()!=actual.size())continue;bool viable=true;int score=0;for(size_t i=0;i<actual.size();++i){if(!isAssignable(actual[i],candidate.params[i])){viable=false;break;}if(actual[i]==candidate.params[i])++score;}if(viable&&score>bestScore){best=&candidate;bestScore=score;ambiguous=false;}else if(viable&&score==bestScore){ambiguous=true;}}if(!best)throw Error("No matching base constructor for super()");if(ambiguous)throw Error("Ambiguous base constructor for super()");s.resolvedFunction=best->symbol;break;}case Stmt::Break:if(breakDepth==0)throw Error("break is only valid inside a loop or switch");break;
      case Stmt::Continue:if(loopDepth==0)throw Error("continue is only valid inside a loop");break;
    }
  }
  bool alwaysReturns(const Stmt& s)const{if(s.kind==Stmt::Return)return true;if(s.kind==Stmt::Block){for(const auto& child:s.children)if(alwaysReturns(*child))return true;return false;}if(s.kind==Stmt::If&&s.second)return alwaysReturns(*s.first)&&alwaysReturns(*s.second);return false;}
  Signature signature(const Function& fn){Signature sig;sig.result=fn.returnType;sig.ownerClass=fn.ownerClass;sig.symbol=fn.symbol;for(const auto& param:fn.params)sig.params.push_back(param.type);return sig;}
  void analyzeFunction(Function& fn){currentClass=fn.ownerClass;currentReturn=fn.returnType;currentConstructor=fn.isConstructor;allowedSuperNode=nullptr;if(fn.isConstructor&&fn.body&&fn.body->kind==Stmt::Block&&!fn.body->children.empty()&&fn.body->children.front()->kind==Stmt::SuperCall)allowedSuperNode=fn.body->children.front().get();if(fn.isConstructor&&!currentClass.empty()){const auto& base=classes.at(currentClass).baseClassName;if(!base.empty()&&!allowedSuperNode){const auto& candidates=classes.at(base).constructors;bool hasZero=std::any_of(candidates.begin(),candidates.end(),[](const Signature& candidate){return candidate.params.empty();});if(!hasZero)throw Error("Base class "+base+" has no zero-argument constructor; add super(arguments) as the first constructor statement");}}push();if(!currentClass.empty())declare("this",classes.at(currentClass).type);for(const auto& param:fn.params)declare(param.name,param.type);checkStmt(*fn.body);pop();if(allowedSuperNode)throw Error("super(arguments) was not analyzed");currentConstructor=false;if(fn.returnType!=Type::Void&&!alwaysReturns(*fn.body))throw Error("Non-void function may finish without returning a value: "+fn.name);}
public:
  void analyze(Program& p){
    if(p.functions.empty()||p.functions[0].name!="main")throw Error("Missing main() entry function");
    if(p.functions[0].returnType!=Type::Void||!p.functions[0].params.empty())throw Error("main() must be declared as void main() with no parameters");
    for(const auto& cls:p.classes){
      ClassInfo info;info.type=userTypeMap.at(cls.name);info.baseClassName=cls.baseClass;
      if(!cls.baseClass.empty()){
        auto parent=classes.find(cls.baseClass);
        if(parent==classes.end())throw Error("Base class '"+cls.baseClass+"' must be declared before derived class '"+cls.name+"'");
        info.baseType=parent->second.type;info.fieldSlots=parent->second.fieldSlots;info.fieldTypes=parent->second.fieldTypes;info.methods=parent->second.methods;
      }
      for(const auto& field:cls.fields){
        if(field.type==Type::Void||isArray(field.type)||isUserType(field.type))throw Error("Class fields currently support scalar primitive types only");
        if(info.fieldSlots.count(field.name))throw Error("Field '"+field.name+"' conflicts with an inherited field in "+cls.name);
        info.fieldSlots[field.name]=(int)info.fieldTypes.size();info.fieldTypes.push_back(field.type);
      }
      if(!classes.emplace(cls.name,std::move(info)).second)throw Error("Duplicate class declaration: "+cls.name);
    }
    for(auto& cls:p.classes){
      auto& info=classes.at(cls.name);
      if(!cls.baseClass.empty())info.methods=classes.at(cls.baseClass).methods;
      for(auto& method:cls.methods){
        Signature sig=signature(method);
        if(method.isConstructor){
          for(const auto& prior:info.constructors)if(prior.params==sig.params)throw Error("Duplicate constructor signature in class "+cls.name);
          std::string symbol=cls.name+".$ctor$";for(const auto& param:method.params){std::string encoded=typeName(param.type);symbol+=std::to_string(encoded.size());symbol+="_";symbol+=encoded;}method.symbol=symbol;sig.symbol=symbol;info.constructors.push_back(sig);info.hasConstructor=true;if(signatures.count(symbol))throw Error("Duplicate constructor symbol: "+symbol);signatures.emplace(symbol,std::move(sig));
          continue;
        }
        auto& overloads=info.methods[method.name];for(const auto& prior:overloads)if(prior.params==sig.params)throw Error("Duplicate or overriding method signature for '"+method.name+"' in "+cls.name);
        std::string symbol=cls.name+"."+method.name+"$";for(const auto& param:method.params){std::string encoded=typeName(param.type);symbol+=std::to_string(encoded.size());symbol+="_";symbol+=encoded;}method.symbol=symbol;sig.symbol=symbol;overloads.push_back(sig);if(signatures.count(symbol))throw Error("Duplicate method symbol: "+symbol);signatures.emplace(symbol,std::move(sig));
      }
    }
    for(auto& fn:p.functions){Signature sig=signature(fn);std::string symbol=fn.name;if(fn.name!="main"){symbol+="$";for(const auto& param:fn.params){std::string encoded=typeName(param.type);symbol+=std::to_string(encoded.size());symbol+="_";symbol+=encoded;}}fn.symbol=symbol;sig.symbol=symbol;auto& overloads=functionOverloads[fn.name];for(const auto& prior:overloads)if(prior.params==sig.params)throw Error("Duplicate function signature: "+fn.name);overloads.push_back(std::move(sig));}
    for(auto& fn:p.functions)analyzeFunction(fn);
    for(auto& cls:p.classes)for(auto& method:cls.methods)analyzeFunction(method);
    currentClass.clear();
  }
};
enum class Op : uint8_t { PushInt=1,PushString,PushBool,Load,Store,Add,Sub,Mul,Div,Mod,Neg,Not,Eq,Ne,Lt,Gt,Le,Ge,And,Or,Jump,JumpFalse,Print,Pop,Halt,NewArray,ArrayGet,ArraySet,ArrayLength,Call,Ret,NewObject,GetField,SetField,Dup,NewArraySized,UiCall,PushFloat,PushDouble };
struct IR { Op op; int64_t arg=0; std::string text; };
struct ClassIR { std::string name; int32_t baseClassId=-1; std::vector<Type> fieldTypes; };
struct FunctionIR { std::string name; std::string ownerClass; int32_t ownerClassId=-1; Type returnType=Type::Void; uint32_t parameterCount=0; uint32_t localCount=0; std::vector<IR> code; };
struct IRProgram { std::vector<ClassIR> classes; std::vector<FunctionIR> functions; };
class IRGenerator {
  std::vector<IR> code; std::map<std::string,int> slots; std::map<std::string,int> functionIds, classIds;
  std::map<std::string,std::map<std::string,int>> fieldSlots;
  std::map<std::string,std::string> baseClasses;
  struct LoopPatch { int continueTarget=-1; std::vector<int> pendingContinues; };
  std::vector<LoopPatch> loopPatches;
  std::vector<std::vector<int>> breakPatches;
  int next=0;
  int emit(Op op,int64_t arg=0,std::string text={}){code.push_back({op,arg,std::move(text)});return (int)code.size()-1;}
  void expression(const Expr& e){
    switch(e.kind){
      case Expr::Integer:emit(Op::PushInt,e.number);break;
      case Expr::Floating:{
        if(e.text=="float"){float value=(float)e.real;uint32_t bits=0;std::memcpy(&bits,&value,sizeof(bits));emit(Op::PushFloat,(int64_t)bits);}
        else{uint64_t bits=0;std::memcpy(&bits,&e.real,sizeof(bits));emit(Op::PushDouble,(int64_t)bits);}
        break;
      }
      case Expr::String:emit(Op::PushString,0,e.text);break;
      case Expr::Boolean:emit(Op::PushBool,e.boolean?1:0);break;
      case Expr::Variable:emit(Op::Load,slots.at(e.text));break;
      case Expr::This:emit(Op::Load,slots.at("this"));break;
      case Expr::NewObject:emit(Op::NewObject,classIds.at(e.text));emit(Op::Dup);for(const auto& arg:e.elements)expression(*arg);emit(Op::Call,functionIds.at(e.resolvedFunction));break;
      case Expr::NewArray:expression(*e.left);emit(Op::NewArraySized,e.text=="int"?(int64_t)Type::Int:e.text=="string"?(int64_t)Type::String:e.text=="float"?(int64_t)Type::Float:e.text=="double"?(int64_t)Type::Double:(int64_t)Type::Bool);break;
      case Expr::FieldAccess:expression(*e.left);emit(Op::GetField,e.resolvedField);break;
      case Expr::MethodCall:if(e.resolvedFunction.rfind("UI.",0)==0||e.resolvedFunction.rfind("AL.",0)==0){for(const auto& arg:e.elements)expression(*arg);emit(Op::UiCall,(int64_t)e.elements.size(),e.resolvedFunction.rfind("UI.",0)==0?e.text:e.resolvedFunction);}else{expression(*e.left);for(const auto& arg:e.elements)expression(*arg);emit(Op::Call,functionIds.at(e.resolvedFunction));}break;
      case Expr::Call:for(const auto& arg:e.elements)expression(*arg);emit(Op::Call,functionIds.at(e.resolvedFunction));break;
      case Expr::ArrayLiteral:for(const auto& item:e.elements)expression(*item);emit(Op::NewArray,(int64_t)e.elements.size());break;
      case Expr::Index:expression(*e.left);expression(*e.right);emit(Op::ArrayGet);break;
      case Expr::Length:expression(*e.left);emit(Op::ArrayLength);break;
      case Expr::Unary:expression(*e.left);emit(e.text=="-"?Op::Neg:Op::Not);break;
      case Expr::Binary:{
        if(e.text=="&&"){expression(*e.left);int jf=emit(Op::JumpFalse,-1);expression(*e.right);int j=emit(Op::Jump,-1);code[jf].arg=(int64_t)code.size();emit(Op::PushBool,0);code[j].arg=(int64_t)code.size();break;}
        if(e.text=="||"){expression(*e.left);int jf=emit(Op::JumpFalse,-1);emit(Op::PushBool,1);int j=emit(Op::Jump,-1);code[jf].arg=(int64_t)code.size();expression(*e.right);code[j].arg=(int64_t)code.size();break;}
        expression(*e.left);expression(*e.right);
        if(e.text=="+")emit(Op::Add);else if(e.text=="-")emit(Op::Sub);else if(e.text=="*")emit(Op::Mul);else if(e.text=="/")emit(Op::Div);else if(e.text=="%")emit(Op::Mod);else if(e.text=="==")emit(Op::Eq);else if(e.text=="!=")emit(Op::Ne);else if(e.text=="<")emit(Op::Lt);else if(e.text==">")emit(Op::Gt);else if(e.text=="<=")emit(Op::Le);else if(e.text==">=")emit(Op::Ge);
        break;
      }
    }
  }
  void statement(const Stmt& s){
    switch(s.kind){
      case Stmt::Block:{auto saved=slots;for(const auto& child:s.children)statement(*child);slots=std::move(saved);break;}
      case Stmt::Declare:{int slot=next++;slots[s.name]=slot;expression(*s.expr);emit(Op::Store,slot);break;}
      case Stmt::Assign:expression(*s.expr);emit(Op::Store,slots.at(s.name));break;
      case Stmt::ArrayAssign:emit(Op::Load,slots.at(s.name));expression(*s.condition);expression(*s.expr);emit(Op::ArraySet);break;
      case Stmt::FieldAssign:expression(*s.condition);expression(*s.expr);emit(Op::SetField,(int64_t)s.incrementExpr->number);break;
      case Stmt::ExprStatement:expression(*s.expr);if(s.expr->inferred!=Type::Void)emit(Op::Pop);break;
      case Stmt::Print:expression(*s.expr);emit(Op::Print);break;
      case Stmt::ChangeWindow:expression(*s.expr);emit(Op::UiCall,1,"openWindow");break;
      case Stmt::Return:if(s.expr)expression(*s.expr);emit(Op::Ret);break;
      case Stmt::If:{expression(*s.condition);int jf=emit(Op::JumpFalse,-1);statement(*s.first);if(s.second){int j=emit(Op::Jump,-1);code[jf].arg=(int64_t)code.size();statement(*s.second);code[j].arg=(int64_t)code.size();}else code[jf].arg=(int64_t)code.size();break;}
      case Stmt::While:{int start=(int)code.size();expression(*s.condition);int jf=emit(Op::JumpFalse,-1);breakPatches.emplace_back();loopPatches.push_back({start,{}});statement(*s.first);for(int j:loopPatches.back().pendingContinues)code[j].arg=start;loopPatches.pop_back();emit(Op::Jump,start);int end=(int)code.size();code[jf].arg=end;for(int j:breakPatches.back())code[j].arg=end;breakPatches.pop_back();break;}
      case Stmt::DoWhile:{int start=(int)code.size();breakPatches.emplace_back();loopPatches.push_back({-1,{}});statement(*s.first);int conditionStart=(int)code.size();for(int j:loopPatches.back().pendingContinues)code[j].arg=conditionStart;loopPatches.pop_back();expression(*s.condition);int jf=emit(Op::JumpFalse,-1);emit(Op::Jump,start);int end=(int)code.size();code[jf].arg=end;for(int j:breakPatches.back())code[j].arg=end;breakPatches.pop_back();break;}
      case Stmt::For:{auto saved=slots;statement(*s.first);int start=(int)code.size();expression(*s.condition);int jf=emit(Op::JumpFalse,-1);breakPatches.emplace_back();loopPatches.push_back({-1,{}});statement(*s.third);int incrementStart=(int)code.size();for(int j:loopPatches.back().pendingContinues)code[j].arg=incrementStart;loopPatches.pop_back();statement(*s.second);emit(Op::Jump,start);int end=(int)code.size();code[jf].arg=end;for(int j:breakPatches.back())code[j].arg=end;breakPatches.pop_back();slots=std::move(saved);break;}
      case Stmt::Foreach:{auto saved=slots;int arraySlot=next++;expression(*s.expr);emit(Op::Store,arraySlot);int indexSlot=next++;emit(Op::PushInt,0);emit(Op::Store,indexSlot);int itemSlot=next++;slots[s.name]=itemSlot;int start=(int)code.size();emit(Op::Load,indexSlot);emit(Op::Load,arraySlot);emit(Op::ArrayLength);emit(Op::Lt);int jf=emit(Op::JumpFalse,-1);emit(Op::Load,arraySlot);emit(Op::Load,indexSlot);emit(Op::ArrayGet);emit(Op::Store,itemSlot);breakPatches.emplace_back();loopPatches.push_back({-1,{}});statement(*s.first);int incrementStart=(int)code.size();for(int j:loopPatches.back().pendingContinues)code[j].arg=incrementStart;loopPatches.pop_back();emit(Op::Load,indexSlot);emit(Op::PushInt,1);emit(Op::Add);emit(Op::Store,indexSlot);emit(Op::Jump,start);int end=(int)code.size();code[jf].arg=end;for(int j:breakPatches.back())code[j].arg=end;breakPatches.pop_back();slots=std::move(saved);break;}case Stmt::Switch:{int switchSlot=next++;expression(*s.expr);emit(Op::Store,switchSlot);breakPatches.emplace_back();std::vector<int> bodyJumps(s.caseValues.size(),-1);int defaultIndex=-1;for(size_t i=0;i<s.caseValues.size();++i){if(s.caseDefault[i]){defaultIndex=(int)i;continue;}emit(Op::Load,switchSlot);expression(*s.caseValues[i]);emit(Op::Eq);int jf=emit(Op::JumpFalse,-1);bodyJumps[i]=emit(Op::Jump,-1);code[jf].arg=(int64_t)code.size();}int noMatch=emit(Op::Jump,-1);std::vector<int> bodyStarts(s.caseValues.size(),-1);for(size_t i=0;i<s.caseValues.size();++i){bodyStarts[i]=(int)code.size();if(bodyJumps[i]>=0)code[bodyJumps[i]].arg=bodyStarts[i];for(const auto& child:s.caseStatements[i])statement(*child);}int end=(int)code.size();code[noMatch].arg=defaultIndex>=0?bodyStarts[(size_t)defaultIndex]:end;for(int j:breakPatches.back())code[j].arg=end;breakPatches.pop_back();break;}
      case Stmt::SuperCall:break;case Stmt::Break:{if(breakPatches.empty())throw Error("break outside switch or loop during code generation");breakPatches.back().push_back(emit(Op::Jump,-1));break;}
      case Stmt::Continue:{if(loopPatches.empty())throw Error("continue outside loop during code generation");int jump=emit(Op::Jump,-1);if(loopPatches.back().continueTarget>=0)code[jump].arg=loopPatches.back().continueTarget;else loopPatches.back().pendingContinues.push_back(jump);break;}
    }
  }
  void compileFunction(const Function& fn,IRProgram& out){
    code.clear();slots.clear();next=0;
    int32_t owner=-1;
    if(!fn.ownerClass.empty()){owner=classIds.at(fn.ownerClass);slots["this"]=next++;}
    for(const auto& param:fn.params){slots[param.name]=next++;}
    if(fn.isConstructor&&!fn.ownerClass.empty()){const std::string& base=baseClasses.at(fn.ownerClass);if(!base.empty()){emit(Op::Load,slots.at("this"));if(fn.body&&fn.body->kind==Stmt::Block&&!fn.body->children.empty()&&fn.body->children.front()->kind==Stmt::SuperCall){const Stmt& call=*fn.body->children.front();for(const auto& arg:call.arguments)expression(*arg);emit(Op::Call,functionIds.at(call.resolvedFunction));}else emit(Op::Call,functionIds.at(base+".$ctor$"));}}
    statement(*fn.body);
    // Every fall-through control-flow edge needs a real instruction target.
    // Explicit RETs may terminate one branch while another branch jumps to the
    // end of the source body. Keep a terminal instruction for that edge.
    if(fn.name=="main")emit(Op::Halt);
    else if(fn.returnType==Type::Void)emit(Op::Ret);
    FunctionIR item;item.name=fn.ownerClass.empty()?(fn.symbol.empty()?fn.name:fn.symbol):(fn.symbol.empty()?fn.ownerClass+"."+fn.name:fn.symbol);item.ownerClass=fn.ownerClass;item.ownerClassId=owner;item.returnType=fn.returnType;item.parameterCount=(uint32_t)fn.params.size();item.localCount=(uint32_t)next;item.code=code;out.functions.push_back(std::move(item));
  }
public:
  IRProgram generate(const Program& p){
    IRProgram out;
    for(size_t i=0;i<p.classes.size();++i)classIds[p.classes[i].name]=(int)i;
    for(size_t i=0;i<p.classes.size();++i){
      const auto& decl=p.classes[i];ClassIR c;c.name=decl.name;baseClasses[decl.name]=decl.baseClass;
      if(!decl.baseClass.empty()){
        int base=classIds.at(decl.baseClass);if(base>=(int)i)throw Error("Base class must appear before derived class");
        c.baseClassId=base;c.fieldTypes=out.classes[(size_t)base].fieldTypes;fieldSlots[decl.name]=fieldSlots[decl.baseClass];
      }
      for(const auto& field:decl.fields){fieldSlots[decl.name][field.name]=(int)c.fieldTypes.size();c.fieldTypes.push_back(field.type);}
      out.classes.push_back(std::move(c));
    }
    int id=0;for(const auto& fn:p.functions)functionIds[fn.symbol.empty()?fn.name:fn.symbol]=id++;
    for(const auto& cls:p.classes)for(const auto& method:cls.methods)functionIds[method.symbol.empty()?cls.name+"."+method.name:method.symbol]=id++;
    for(const auto& fn:p.functions)compileFunction(fn,out);
    for(const auto& cls:p.classes)for(const auto& method:cls.methods)compileFunction(method,out);
    return out;
  }
};struct Bytecode { Op op; int64_t arg=0; std::string text; };
struct ClassBC { std::string name; int32_t baseClassId=-1; std::vector<Type> fieldTypes; };
struct FunctionBC { std::string name; int32_t ownerClassId=-1; Type returnType=Type::Void; uint32_t parameterCount=0; uint32_t localCount=0; std::vector<Bytecode> code; };
struct BytecodeProgram { std::vector<ClassBC> classes; std::vector<FunctionBC> functions; };
class BytecodeLowerer {
public:
  BytecodeProgram lower(const IRProgram& ir){
    BytecodeProgram out;
    for(const auto& cls:ir.classes)out.classes.push_back({cls.name,cls.baseClassId,cls.fieldTypes});
    for(const auto& fn:ir.functions){
      FunctionBC b;b.name=fn.name;b.ownerClassId=fn.ownerClassId;b.returnType=fn.returnType;b.parameterCount=fn.parameterCount;b.localCount=fn.localCount;
      for(const auto& i:fn.code)b.code.push_back({i.op,i.arg,i.text});
      out.functions.push_back(std::move(b));
    }
    return out;
  }
};
static void writeU32(std::ofstream& f,uint32_t x){for(int i=0;i<4;++i)f.put((char)(x>>(8*i)));}
static uint32_t readU32(std::ifstream& f){uint32_t x=0;for(int i=0;i<4;++i){int c=f.get();if(c==EOF)throw Error("Truncated .room file");x|=(uint32_t)(uint8_t)c<<(8*i);}return x;}
static void writeU64(std::ofstream& f,uint64_t x){for(int i=0;i<8;++i)f.put((char)(x>>(8*i)));}
static uint64_t readU64(std::ifstream& f){uint64_t x=0;for(int i=0;i<8;++i){int c=f.get();if(c==EOF)throw Error("Truncated .room file");x|=(uint64_t)(uint8_t)c<<(8*i);}return x;}
static void writeString(std::ofstream& f,const std::string& value){if(value.size()>1000000)throw Error("String too long for .room file");writeU32(f,(uint32_t)value.size());f.write(value.data(),(std::streamsize)value.size());}
static std::string readString(std::ifstream& f){uint32_t n=readU32(f);if(n>1000000)throw Error("String length limit exceeded");std::string value(n,'\0');if(n){f.read(value.data(),n);if((uint32_t)f.gcount()!=n)throw Error("Truncated string in .room file");}return value;}
static void saveRoom(const std::string& path,const BytecodeProgram& program){
  std::ofstream f(path,std::ios::binary);if(!f)throw Error("Cannot create output file");
  f.write("ALRM",4);writeU32(f,10);writeU32(f,(uint32_t)program.classes.size());
  for(const auto& cls:program.classes){writeString(f,cls.name);writeU32(f,(uint32_t)cls.baseClassId);writeU32(f,(uint32_t)cls.fieldTypes.size());for(Type type:cls.fieldTypes)writeU32(f,(uint32_t)type);}
  writeU32(f,(uint32_t)program.functions.size());
  for(const auto& fn:program.functions){
    writeString(f,fn.name);writeU32(f,(uint32_t)fn.ownerClassId);writeU32(f,(uint32_t)fn.returnType);writeU32(f,fn.parameterCount);writeU32(f,fn.localCount);writeU32(f,(uint32_t)fn.code.size());
    for(const auto& i:fn.code){f.put((char)i.op);writeU64(f,(uint64_t)i.arg);writeString(f,i.text);}
  }
  if(!f)throw Error("Failed writing .room file");
}
static BytecodeProgram loadRoom(const std::string& path){
  std::ifstream f(path,std::ios::binary);if(!f)throw Error("Cannot open .room file");
  char magic[4];f.read(magic,4);if(f.gcount()!=4||std::string(magic,4)!="ALRM")throw Error("Invalid .room magic");
  if(readU32(f)!=10)throw Error("Unsupported .room version (expected 10)");
  BytecodeProgram program;uint32_t classCount=readU32(f);if(classCount>10000)throw Error("Class count limit exceeded");
  for(uint32_t i=0;i<classCount;++i){ClassBC cls;cls.name=readString(f);cls.baseClassId=(int32_t)readU32(f);if(cls.baseClassId < -1 || (cls.baseClassId>=0&&(uint32_t)cls.baseClassId>=i))throw Error("Invalid or forward class inheritance reference");uint32_t fields=readU32(f);if(fields>100000)throw Error("Class field count limit exceeded");for(uint32_t j=0;j<fields;++j){uint32_t type=readU32(f);if(type!=(uint32_t)Type::Int&&type!=(uint32_t)Type::String&&type!=(uint32_t)Type::Bool&&type!=(uint32_t)Type::Float&&type!=(uint32_t)Type::Double)throw Error("Unsupported class field type in .room v10");cls.fieldTypes.push_back((Type)type);}program.classes.push_back(std::move(cls));}
  uint32_t n=readU32(f);if(n==0||n>10000)throw Error("Invalid function count");program.functions.reserve(n);
  for(uint32_t j=0;j<n;++j){
    FunctionBC fn;fn.name=readString(f);fn.ownerClassId=(int32_t)readU32(f);uint32_t ty=readU32(f);if(ty>100000||(ty>=100&&ty-100>=classCount)||(ty>(uint32_t)Type::DoubleArray&&ty<100))throw Error("Invalid function return type");fn.returnType=(Type)ty;
    fn.parameterCount=readU32(f);fn.localCount=readU32(f);if(fn.parameterCount>fn.localCount||fn.localCount>100000)throw Error("Invalid function local/parameter count");
    uint32_t count=readU32(f);if(count==0||count>1000000)throw Error("Invalid instruction count");fn.code.reserve(count);
    for(uint32_t k=0;k<count;++k){int op=f.get();if(op<1||op>(int)Op::PushDouble)throw Error("Invalid opcode");int64_t arg=(int64_t)readU64(f);std::string text=readString(f);fn.code.push_back({(Op)op,arg,std::move(text)});}
    program.functions.push_back(std::move(fn));
  }
  if(f.peek()!=EOF)throw Error("Unexpected trailing bytes in .room file");
  return program;
}
static int stackDelta(Op op){
  switch(op){
    case Op::PushInt:case Op::PushString:case Op::PushBool:case Op::PushFloat:case Op::PushDouble:case Op::Load:case Op::NewObject:return 1;
    case Op::Store:case Op::JumpFalse:case Op::Print:case Op::Pop:return -1;
    case Op::Add:case Op::Sub:case Op::Mul:case Op::Div:case Op::Mod:case Op::Eq:case Op::Ne:case Op::Lt:case Op::Gt:case Op::Le:case Op::Ge:case Op::And:case Op::Or:case Op::ArrayGet:return -1;
    case Op::ArraySet:return -3;
    case Op::SetField:return -2;
    case Op::Dup:return 1;
    default:return 0;
  }
}
static void verify(const BytecodeProgram& program){
  const auto& functions=program.functions;
  if(functions.empty()||functions[0].name!="main"||functions[0].ownerClassId!=-1)throw Error(".room must start with global main function");
  if(functions[0].returnType!=Type::Void||functions[0].parameterCount!=0)throw Error("Invalid main function signature");
  std::map<std::string,bool> names;
  for(size_t ci=0;ci<program.classes.size();++ci){const auto& cls=program.classes[ci];if(cls.name.empty()||names.count("class:"+cls.name))throw Error("Duplicate or empty class name");names["class:"+cls.name]=true;if(cls.baseClassId < -1 || (cls.baseClassId>=0&&(uint32_t)cls.baseClassId>=ci))throw Error("Invalid class inheritance graph");}
  for(const auto& fn:functions){if(fn.name.empty()||names.count("function:"+fn.name))throw Error("Empty or duplicate function name");names["function:"+fn.name]=true;if(fn.ownerClassId < -1 || (fn.ownerClassId>=0&&(uint32_t)fn.ownerClassId>=program.classes.size()))throw Error("Invalid method owner class");}
  for(size_t fi=0;fi<functions.size();++fi){
    const auto& fn=functions[fi];if(fn.code.empty())throw Error("Empty function body: "+fn.name);
    if(fn.ownerClassId>=0&&fn.localCount<fn.parameterCount+1)throw Error("Method does not have room for its this parameter");
    std::vector<int> depth(fn.code.size(),-1);std::queue<size_t> q;depth[0]=0;q.push(0);
    while(!q.empty()){
      size_t pc=q.front();q.pop();const auto& i=fn.code[pc];
      if((i.op==Op::Load||i.op==Op::Store)&&(i.arg<0||(uint64_t)i.arg>=fn.localCount))throw Error("Invalid local slot");
      if(i.op==Op::NewObject&&(i.arg<0||(uint64_t)i.arg>=program.classes.size()))throw Error("Invalid class allocation target");
      if((i.op==Op::GetField||i.op==Op::SetField)&&(i.arg<0||i.arg>100000))throw Error("Invalid field index");
      int before=depth[pc],need=0,delta=stackDelta(i.op);
      switch(i.op){
        case Op::Store:case Op::JumpFalse:case Op::Print:case Op::Pop:case Op::ArrayLength:case Op::GetField:case Op::Dup:need=1;break;
        case Op::Add:case Op::Sub:case Op::Mul:case Op::Div:case Op::Mod:case Op::Eq:case Op::Ne:case Op::Lt:case Op::Gt:case Op::Le:case Op::Ge:case Op::And:case Op::Or:case Op::ArrayGet:case Op::SetField:need=2;break;
        case Op::ArraySet:need=3;break;
        case Op::NewArray:if(i.arg<0||i.arg>100000)throw Error("Invalid array literal size");need=(int)i.arg;delta=1-(int)i.arg;break;
        case Op::NewArraySized:if(i.arg!=(int64_t)Type::Int&&i.arg!=(int64_t)Type::String&&i.arg!=(int64_t)Type::Bool&&i.arg!=(int64_t)Type::Float&&i.arg!=(int64_t)Type::Double)throw Error("Invalid sized-array element type");need=1;delta=0;break;
        case Op::UiCall:if(i.arg<0||i.arg>6)throw Error("Invalid UI call argument count");need=(int)i.arg;delta=(i.text=="getInt"||i.text=="collides"||i.text=="AL.Core.version"||i.text=="AL.Core.toString"||i.text=="AL.Math.sign"||i.text=="AL.Math.clamp"||i.text=="AL.Math.sin"||i.text=="AL.Math.cos"||i.text=="AL.Math.tan"||i.text=="AL.Math.asin"||i.text=="AL.Math.acos"||i.text=="AL.Math.atan"||i.text=="AL.Math.log"||i.text=="AL.Math.log10"||i.text=="AL.Math.exp"||i.text=="AL.Math.radians"||i.text=="AL.Math.degrees"||i.text=="AL.Math.atan2"||i.text=="AL.Math.hypot"||i.text=="AL.Math.lerp"||i.text=="AL.Math.abs"||i.text=="AL.Math.min"||i.text=="AL.Math.max"||i.text=="AL.Math.sqrt"||i.text=="AL.Math.pow"||i.text=="AL.Math.floor"||i.text=="AL.Math.ceil"||i.text=="AL.Math.round"||i.text=="AL.String.length"||i.text=="AL.String.trim"||i.text=="AL.String.upper"||i.text=="AL.String.lower"||i.text=="AL.String.contains"||i.text=="AL.String.startsWith"||i.text=="AL.String.endsWith"||i.text=="AL.String.replace"||i.text=="AL.String.isEmpty"||i.text=="AL.String.indexOf"||i.text=="AL.String.lastIndexOf"||i.text=="AL.String.repeat"||i.text=="AL.Collections.size"||i.text=="AL.Collections.copy"||i.text=="AL.Collections.contains"||i.text=="AL.Collections.indexOf"||i.text=="AL.Collections.append"||i.text=="AL.Collections.removeAt"||i.text=="AL.Collections.clear"||i.text=="AL.Files.exists"||i.text=="AL.Files.readText"||i.text=="AL.Files.size"||i.text=="AL.Files.delete"||i.text=="AL.Files.writeText"||i.text=="AL.Files.appendText"||i.text=="AL.System.platform"||i.text=="AL.System.uptimeMillis"||i.text=="AL.System.randomInt"||i.text=="AL.Network.resolve"||i.text=="AL.Network.canConnect"||i.text=="AL.Database.put"||i.text=="AL.Database.get"||i.text=="AL.Database.contains"||i.text=="AL.Database.remove"||i.text=="AL.Audio.isSupported")?1-(int)i.arg:-(int)i.arg;break;
        case Op::Call:{
          if(i.arg<=0||(uint64_t)i.arg>=functions.size())throw Error("Invalid call target");
          const auto& target=functions[(size_t)i.arg];need=(int)target.parameterCount+(target.ownerClassId>=0?1:0);delta=(target.returnType==Type::Void?0:1)-need;break;
        }
        case Op::Ret:need=fn.returnType==Type::Void?0:1;break;
        default:break;
      }
      if(before<need)throw Error("Bytecode stack underflow at "+fn.name+" instruction "+std::to_string(pc));
      if(i.op==Op::Ret){if(before!=need)throw Error("Invalid stack at RET in function "+fn.name);continue;}
      if(i.op==Op::Halt){if(fn.name!="main"||before!=0)throw Error("Invalid HALT in bytecode");continue;}
      int after=before+delta;
      auto visit=[&](int64_t dest){if(dest<0||(uint64_t)dest>=fn.code.size())throw Error("Invalid jump target");size_t d=(size_t)dest;if(depth[d]==-1){depth[d]=after;q.push(d);}else if(depth[d]!=after)throw Error("Inconsistent stack depth at control-flow join");};
      if(i.op==Op::Jump)visit(i.arg);
      else if(i.op==Op::JumpFalse){visit(i.arg);if(pc+1<fn.code.size())visit((int64_t)pc+1);}
      else if(i.op!=Op::Halt){if(pc+1>=fn.code.size())throw Error("Execution can fall off end of function "+fn.name);visit((int64_t)pc+1);}
    }
  }
}
struct Array;
struct Object;
using ArrayPtr=std::shared_ptr<Array>;
using ObjectPtr=std::shared_ptr<Object>;
using Value=std::variant<int64_t,std::string,bool,ArrayPtr,ObjectPtr,float,double>;
struct Array { std::vector<Value> items; size_t elementKind=std::numeric_limits<size_t>::max(); };
struct Object { size_t classId=0; std::vector<Value> fields; };
static bool isInstanceOf(size_t actual,size_t expected,const std::vector<ClassBC>& classes){while(actual<classes.size()){if(actual==expected)return true;int32_t parent=classes[actual].baseClassId;if(parent<0)return false;actual=(size_t)parent;}return false;}
static std::string show(const Value& v){
  if(auto x=std::get_if<int64_t>(&v))return std::to_string(*x);
  if(auto x=std::get_if<std::string>(&v))return *x;
  if(auto x=std::get_if<bool>(&v))return *x?"true":"false";
  if(auto x=std::get_if<float>(&v)){std::ostringstream out;out<<std::setprecision(7)<<*x;return out.str();}
  if(auto x=std::get_if<double>(&v)){std::ostringstream out;out<<std::setprecision(15)<<*x;return out.str();}
  if(auto a=std::get_if<ArrayPtr>(&v))return "[array length="+std::to_string((*a)->items.size())+"]";
  return "[object]";
}
static int64_t integer(const Value& v){if(auto x=std::get_if<int64_t>(&v))return *x;throw Error("Runtime type error: expected int");}
static bool boolean(const Value& v){if(auto x=std::get_if<bool>(&v))return *x;throw Error("Runtime type error: expected boolean");}
static int64_t checkedAdd(int64_t a,int64_t b){int64_t r;if(__builtin_add_overflow(a,b,&r))throw Error("Integer overflow");return r;}
static int64_t checkedSub(int64_t a,int64_t b){int64_t r;if(__builtin_sub_overflow(a,b,&r))throw Error("Integer overflow");return r;}
static int64_t checkedMul(int64_t a,int64_t b){int64_t r;if(__builtin_mul_overflow(a,b,&r))throw Error("Integer overflow");return r;}

namespace fs = std::filesystem;
static fs::path sandboxRoot() {
  const char* configured=std::getenv("ALVM_DATA_DIR");
  fs::path root=configured&&*configured?fs::path(configured):(fs::current_path()/".alvm-data");
  std::error_code ec;fs::create_directories(root,ec);if(ec)throw Error("Cannot create AL data sandbox: "+ec.message());
  fs::path canonical=fs::weakly_canonical(root,ec);if(ec)throw Error("Cannot resolve AL data sandbox: "+ec.message());return canonical;
}
static bool safeRelativePath(const std::string& value) {
  if(value.empty()||value.size()>240||value.front()=='/'||value.find('\\')!=std::string::npos)return false;
  size_t start=0;
  while(start<value.size()){
    size_t end=value.find('/',start);std::string part=value.substr(start,end==std::string::npos?std::string::npos:end-start);
    if(part.empty()||part=="."||part=="..")return false;
    for(unsigned char ch:part)if(!((ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z')||(ch>='0'&&ch<='9')||ch=='_'||ch=='-'||ch=='.'))return false;
    if(end==std::string::npos)break;start=end+1;
  }
  return true;
}
static bool isWithin(const fs::path& root,const fs::path& candidate) {
  auto r=root.begin(),c=candidate.begin();for(;r!=root.end()&&c!=candidate.end();++r,++c)if(*r!=*c)return false;return r==root.end();
}
static fs::path sandboxPath(const std::string& value,bool createParent=false) {
  if(!safeRelativePath(value))throw Error("AL path must be a safe relative path without '.' or '..' segments");
  fs::path root=sandboxRoot(),candidate=root/fs::path(value),parent=candidate.parent_path();std::error_code ec;
  if(createParent){fs::create_directories(parent,ec);if(ec)throw Error("Cannot create AL data directory: "+ec.message());}
  fs::path canonicalParent=fs::weakly_canonical(parent,ec);if(ec||!isWithin(root,canonicalParent))throw Error("AL path escapes the data sandbox");
  fs::path result=canonicalParent/candidate.filename();
  if(fs::exists(result,ec)){if(ec)throw Error("Cannot inspect AL file path");fs::path resolved=fs::canonical(result,ec);if(ec||!isWithin(root,resolved))throw Error("AL path resolves outside the data sandbox");return resolved;}
  return result;
}
static std::string hexEncode(const std::string& input) {
  static const char* digits="0123456789abcdef";std::string output;output.reserve(input.size()*2);
  for(unsigned char byte:input){output.push_back(digits[byte>>4]);output.push_back(digits[byte&15]);}return output;
}
static std::string hexDecode(const std::string& input) {
  if(input.size()%2)throw Error("Corrupt AL database record");std::string output;output.reserve(input.size()/2);
  auto digit=[](char ch)->int{if(ch>='0'&&ch<='9')return ch-'0';if(ch>='a'&&ch<='f')return ch-'a'+10;if(ch>='A'&&ch<='F')return ch-'A'+10;return -1;};
  for(size_t i=0;i<input.size();i+=2){int a=digit(input[i]),b=digit(input[i+1]);if(a<0||b<0)throw Error("Corrupt AL database record");output.push_back((char)((a<<4)|b));}return output;
}
static std::map<std::string,std::string> readDatabase(const std::string& name) {
  if(!safeRelativePath(name)||name.find('/')!=std::string::npos)throw Error("AL.Database name must be one safe path segment");
  fs::path file=sandboxPath("database/"+name+".aldb",false);std::map<std::string,std::string> values;
  std::ifstream input(file,std::ios::binary);if(!input)return values;
  std::string line;size_t bytes=0;while(std::getline(input,line)){bytes+=line.size()+1;if(bytes>4*1024*1024)throw Error("AL database exceeds 4 MiB");size_t split=line.find('=');if(split==std::string::npos)throw Error("Corrupt AL database record");values[hexDecode(line.substr(0,split))]=hexDecode(line.substr(split+1));}return values;
}
static void writeDatabase(const std::string& name,const std::map<std::string,std::string>& values) {
  fs::path file=sandboxPath("database/"+name+".aldb",true),temporary=file;temporary+=".tmp";
  std::ofstream output(temporary,std::ios::binary|std::ios::trunc);if(!output)throw Error("Cannot write AL database");
  size_t bytes=0;for(const auto& entry:values){std::string line=hexEncode(entry.first)+"="+hexEncode(entry.second)+"\n";bytes+=line.size();if(bytes>4*1024*1024)throw Error("AL database exceeds 4 MiB");output.write(line.data(),(std::streamsize)line.size());}
  output.flush();if(!output)throw Error("Failed writing AL database");output.close();std::error_code ec;fs::rename(temporary,file,ec);if(ec){fs::remove(file,ec);ec.clear();fs::rename(temporary,file,ec);}if(ec)throw Error("Cannot commit AL database: "+ec.message());
}
static std::string resolveNetworkHost(const std::string& host) {
#if defined(_WIN32)
  (void)host;throw Error("AL.Network.resolve is not available in this Windows build");
#else
  if(host.empty()||host.size()>253)throw Error("AL.Network host is invalid");
  addrinfo hints{};hints.ai_family=AF_UNSPEC;hints.ai_socktype=SOCK_STREAM;addrinfo* result=nullptr;
  int status=getaddrinfo(host.c_str(),"0",&hints,&result);if(status!=0||!result)throw Error("AL.Network could not resolve host");
  char address[NI_MAXHOST]{};int rc=getnameinfo(result->ai_addr,(socklen_t)result->ai_addrlen,address,sizeof(address),nullptr,0,NI_NUMERICHOST);freeaddrinfo(result);
  if(rc!=0)throw Error("AL.Network could not format resolved address");return address;
#endif
}
static bool networkCanConnect(const std::string& host,int64_t port,int64_t timeoutMs) {
#if defined(_WIN32)
  (void)host;(void)port;(void)timeoutMs;throw Error("AL.Network.canConnect is not available in this Windows build");
#else
  if(port<1||port>65535||timeoutMs<1||timeoutMs>30000)throw Error("AL.Network port must be 1..65535 and timeout must be 1..30000 ms");
  if(host.empty()||host.size()>253)throw Error("AL.Network host is invalid");
  addrinfo hints{};hints.ai_family=AF_UNSPEC;hints.ai_socktype=SOCK_STREAM;addrinfo* result=nullptr;std::string service=std::to_string(port);
  if(getaddrinfo(host.c_str(),service.c_str(),&hints,&result)!=0)return false;
  bool connected=false;
  for(addrinfo* item=result;item&&!connected;item=item->ai_next){
    int fd=socket(item->ai_family,item->ai_socktype,item->ai_protocol);if(fd<0)continue;
    int flags=fcntl(fd,F_GETFL,0);if(flags<0||fcntl(fd,F_SETFL,flags|O_NONBLOCK)<0){close(fd);continue;}
    int rc=connect(fd,item->ai_addr,(socklen_t)item->ai_addrlen);
    if(rc==0)connected=true;
    else if(errno==EINPROGRESS){pollfd descriptor{};descriptor.fd=fd;descriptor.events=POLLOUT;int ready=poll(&descriptor,1,(int)timeoutMs);if(ready>0){int errorCode=0;socklen_t size=sizeof(errorCode);if(getsockopt(fd,SOL_SOCKET,SO_ERROR,&errorCode,&size)==0&&errorCode==0)connected=true;}}
    close(fd);
  }
  freeaddrinfo(result);return connected;
#endif
}
static int64_t uptimeMillis() {
  static const auto started=std::chrono::steady_clock::now();
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count();
}
static std::string platformName() {
#if defined(__ANDROID__)
  return "android";
#elif defined(_WIN32)
  return "windows";
#elif defined(__APPLE__)
  return "macos";
#elif defined(__linux__)
  return "linux";
#else
  return "unknown";
#endif
}
struct UiElement { std::string kind,id,text,callback; int64_t x=0,y=0,w=0,h=0,color=0xFFFFFFFF; };
static std::map<std::string,double> activeUiVelocityY;
static std::map<std::string,double> activeUiPhysicsY;
static std::string activeUiTitle="AL Application";
static bool activeUiVisible=false;
static std::vector<UiElement> activeUiElements;
static std::map<std::string,int64_t> activeUiInts;
static std::string activeFrameCallback;
static int activeFrameRate=0;
static std::string jsonEscape(const std::string& value){
  std::string out;for(unsigned char ch:value){switch(ch){
    case '"':out+="\\\"";break;case '\\':out+="\\\\";break;
    case '\n':out+="\\n";break;case '\r':out+="\\r";break;case '\t':out+="\\t";break;
    default:if(ch<32){const char* hex="0123456789abcdef";out+="\\u00";out+=hex[ch>>4];out+=hex[ch&15];}else out+=(char)ch;
  }}return out;
}
static std::string uiJson(){
  std::string out="{\"title\":\""+jsonEscape(activeUiTitle)+"\",\"visible\":"+(activeUiVisible?"true":"false")+",\"frameCallback\":\""+jsonEscape(activeFrameCallback)+"\",\"frameRate\":"+std::to_string(activeFrameRate)+",\"elements\":[";
  for(size_t i=0;i<activeUiElements.size();++i){const auto& e=activeUiElements[i];if(i)out+=",";
    out+="{\"kind\":\""+jsonEscape(e.kind)+"\",\"id\":\""+jsonEscape(e.id)+"\",\"text\":\""+jsonEscape(e.text)+"\",\"callback\":\""+jsonEscape(e.callback)+"\",\"x\":"+std::to_string(e.x)+",\"y\":"+std::to_string(e.y)+",\"w\":"+std::to_string(e.w)+",\"h\":"+std::to_string(e.h)+",\"color\":"+std::to_string(e.color)+"}";
  }return out+"]}";
}
static bool uiElementsCollide(const UiElement& a,const UiElement& b){
  auto bounds=[](const UiElement& e,std::array<double,4>& out)->bool{
    if(e.kind=="rect"||e.kind=="sprite"){out={(double)e.x,(double)e.y,(double)(e.x+e.w),(double)(e.y+e.h)};return true;}
    if(e.kind=="circle"){double radius=(double)e.w;out={(double)e.x-radius,(double)e.y-radius,(double)e.x+radius,(double)e.y+radius};return true;}
    return false;
  };
  std::array<double,4> left{},right{};
  if(!bounds(a,left)||!bounds(b,right))return false;
  return left[0]<right[2]&&left[2]>right[0]&&left[1]<right[3]&&left[3]>right[1];
}
static constexpr size_t kMaxCallDepth = 1024;
static constexpr size_t kMaxActiveFrameLocalSlots = 1000000;

static void execute(const BytecodeProgram& program,const std::string& entryName="main",const std::string& eventValue=""){
  verify(program);const auto& functions=program.functions;const auto& classes=program.classes;
  struct Frame{size_t function=0,pc=0;std::vector<std::optional<Value>> locals;size_t stackBase=0;};
  std::vector<Value> stack;
  auto pop=[&](){if(stack.empty())throw Error("Runtime stack underflow");Value v=std::move(stack.back());stack.pop_back();return v;};
  size_t entryIndex=0;
  if(entryName=="main"){activeUiTitle="AL Application";activeUiVisible=false;activeUiElements.clear();activeUiInts.clear();activeUiVelocityY.clear();activeUiPhysicsY.clear();activeFrameCallback.clear();activeFrameRate=0;}
  else {
    bool found=false;for(size_t index=1;index<functions.size();++index){const auto& candidate=functions[index];if((candidate.name==entryName||candidate.name.rfind(entryName+"$",0)==0)&&candidate.ownerClassId<0&&candidate.parameterCount==1&&candidate.returnType==Type::Void){if(found)throw Error("Ambiguous UI event handler: "+entryName);entryIndex=index;found=true;}}
    if(!found)throw Error("Unknown UI event handler: "+entryName);
  }
  Frame entry;entry.function=entryIndex;entry.locals.resize(functions[entryIndex].localCount);
  if(entryName!="main"){
    if(entry.locals.empty())throw Error("UI event handler has no parameter");
    std::string callbackValue=eventValue;
    if(eventValue.rfind("@touch|",0)==0){
      size_t first=eventValue.find('|',7),second=first==std::string::npos?first:eventValue.find('|',first+1);
      if(first==std::string::npos||second==std::string::npos)throw Error("Invalid touch event payload");
      callbackValue=eventValue.substr(7,first-7);
      try{
        activeUiInts["touchX"]=std::stoll(eventValue.substr(first+1,second-first-1));
        activeUiInts["touchY"]=std::stoll(eventValue.substr(second+1));
      }catch(...){throw Error("Invalid touch coordinates");}
    }
    entry.locals[0]=callbackValue;
  }
  size_t activeLocalSlots=entry.locals.size();
  if(activeLocalSlots>kMaxActiveFrameLocalSlots)throw Error("Entry frame exceeds the active local-slot budget");
  std::vector<Frame> frames;frames.push_back(std::move(entry));
  while(!frames.empty()){
    Frame& frame=frames.back();const auto& fn=functions[frame.function];if(frame.pc>=fn.code.size())throw Error("Instruction pointer outside function");const auto& i=fn.code[frame.pc++];
    switch(i.op){
      case Op::Dup:if(stack.empty())throw Error("DUP on empty stack");stack.push_back(stack.back());break;
      case Op::PushInt:stack.emplace_back(i.arg);break;
      case Op::PushString:stack.emplace_back(i.text);break;
      case Op::PushBool:stack.emplace_back(i.arg!=0);break;
      case Op::PushFloat:{uint32_t bits=(uint32_t)i.arg;float value=0.0f;std::memcpy(&value,&bits,sizeof(value));stack.emplace_back(value);break;}
      case Op::PushDouble:{uint64_t bits=(uint64_t)i.arg;double value=0.0;std::memcpy(&value,&bits,sizeof(value));stack.emplace_back(value);break;}
      case Op::Load:{if(i.arg<0||(uint64_t)i.arg>=frame.locals.size()||!frame.locals[(size_t)i.arg])throw Error("Read of uninitialized local variable");stack.push_back(*frame.locals[(size_t)i.arg]);break;}
      case Op::Store:{if(i.arg<0||(uint64_t)i.arg>=frame.locals.size())throw Error("Invalid local slot");frame.locals[(size_t)i.arg]=pop();break;}
      case Op::Print:std::cout<<show(pop())<<'\n';break;
      case Op::Pop:pop();break;
      case Op::UiCall:{
        std::vector<Value> args((size_t)i.arg);for(size_t k=args.size();k>0;--k)args[k-1]=pop();
        if(i.text.rfind("AL.Math.",0)==0) {
          auto asDouble=[&](size_t n)->double {
            if(n>=args.size())throw Error("AL.Math missing argument");
            if(auto v=std::get_if<double>(&args[n]))return *v;
            throw Error("AL.Math expected double argument");
          };
          auto sameNumeric=[&](size_t n)->Value {
            if(n>=args.size())throw Error("AL.Math missing argument");
            if(auto v=std::get_if<int64_t>(&args[n]))return *v;
            if(auto v=std::get_if<float>(&args[n]))return *v;
            if(auto v=std::get_if<double>(&args[n]))return *v;
            throw Error("AL.Math expected numeric argument");
          };
          if(i.text=="AL.Math.abs") {
            Value v=sameNumeric(0);
            if(auto n=std::get_if<int64_t>(&v)){if(*n==std::numeric_limits<int64_t>::min())throw Error("Integer overflow in AL.Math.abs");stack.emplace_back(*n<0?-*n:*n);}
            else if(auto n=std::get_if<float>(&v))stack.emplace_back(std::fabs(*n));
            else stack.emplace_back(std::fabs(std::get<double>(v)));
          } else if(i.text=="AL.Math.min"||i.text=="AL.Math.max") {
            Value a=sameNumeric(0),b=sameNumeric(1);
            if(a.index()!=b.index())throw Error("AL.Math.min/max operand type mismatch");
            if(auto x=std::get_if<int64_t>(&a)){auto y=std::get<int64_t>(b);stack.emplace_back(i.text=="AL.Math.min"?std::min(*x,y):std::max(*x,y));}
            else if(auto x=std::get_if<float>(&a)){auto y=std::get<float>(b);stack.emplace_back(i.text=="AL.Math.min"?std::min(*x,y):std::max(*x,y));}
            else {auto xDouble=std::get<double>(a),yDouble=std::get<double>(b);stack.emplace_back(i.text=="AL.Math.min"?std::min(xDouble,yDouble):std::max(xDouble,yDouble));}
          } else if(i.text=="AL.Math.sqrt") {
            double value=asDouble(0);if(value<0)throw Error("AL.Math.sqrt domain error");stack.emplace_back(std::sqrt(value));
          } else if(i.text=="AL.Math.hypot") {
            double result=std::hypot(asDouble(0),asDouble(1));if(!std::isfinite(result))throw Error("AL.Math.hypot result is not finite");stack.emplace_back(result);
          } else if(i.text=="AL.Math.lerp") {
            double from=asDouble(0),to=asDouble(1),amount=asDouble(2);double result=from+(to-from)*amount;if(!std::isfinite(result))throw Error("AL.Math.lerp result is not finite");stack.emplace_back(result);
          } else if(i.text=="AL.Math.pow") stack.emplace_back(std::pow(asDouble(0),asDouble(1)));
          else if(i.text=="AL.Math.floor"||i.text=="AL.Math.ceil"||i.text=="AL.Math.round") {
            double value=asDouble(0);
            double rounded=i.text=="AL.Math.floor"?std::floor(value):i.text=="AL.Math.ceil"?std::ceil(value):std::round(value);
            const double upperExclusive=9223372036854775808.0;
            const double lowerInclusive=-9223372036854775808.0;
            if(!std::isfinite(rounded)||rounded<lowerInclusive||rounded>=upperExclusive)throw Error("AL.Math rounding result is outside int range");
            stack.emplace_back((int64_t)rounded);
          }
          else if(i.text=="AL.Math.clamp") {
            Value value=sameNumeric(0),low=sameNumeric(1),high=sameNumeric(2);
            if(value.index()!=low.index()||value.index()!=high.index())throw Error("AL.Math.clamp operand type mismatch");
            if(auto v=std::get_if<int64_t>(&value)){auto lo=std::get<int64_t>(low),hi=std::get<int64_t>(high);if(lo>hi)throw Error("AL.Math.clamp minimum exceeds maximum");stack.emplace_back(std::max(lo,std::min(*v,hi)));}
            else if(auto v=std::get_if<float>(&value)){auto lo=std::get<float>(low),hi=std::get<float>(high);if(lo>hi)throw Error("AL.Math.clamp minimum exceeds maximum");stack.emplace_back(std::max(lo,std::min(*v,hi)));}
            else {double doubleValue=std::get<double>(value);double lowValue=std::get<double>(low);double highValue=std::get<double>(high);if(lowValue>highValue)throw Error("AL.Math.clamp minimum exceeds maximum");stack.emplace_back(std::max(lowValue,std::min(doubleValue,highValue)));}
          } else if(i.text=="AL.Math.sign") {
            Value value=sameNumeric(0);int sign=0;
            if(auto v=std::get_if<int64_t>(&value))sign=(*v>0)-(*v<0);
            else if(auto v=std::get_if<float>(&value))sign=(*v>0)-(*v<0);
            else {double doubleValue=std::get<double>(value);sign=(doubleValue>0)-(doubleValue<0);}
            stack.emplace_back((int64_t)sign);
          } else if(i.text.rfind("AL.Math.",0)==0 && args.size()>=1) {
            double value=asDouble(0),result=0.0;
            if(i.text=="AL.Math.sin")result=std::sin(value);
            else if(i.text=="AL.Math.cos")result=std::cos(value);
            else if(i.text=="AL.Math.tan")result=std::tan(value);
            else if(i.text=="AL.Math.asin")result=std::asin(value);
            else if(i.text=="AL.Math.acos")result=std::acos(value);
            else if(i.text=="AL.Math.atan")result=std::atan(value);
            else if(i.text=="AL.Math.log")result=std::log(value);
            else if(i.text=="AL.Math.log10")result=std::log10(value);
            else if(i.text=="AL.Math.exp")result=std::exp(value);
            else if(i.text=="AL.Math.radians")result=value*3.14159265358979323846/180.0;
            else if(i.text=="AL.Math.degrees")result=value*180.0/3.14159265358979323846;
            else if(i.text=="AL.Math.atan2")result=std::atan2(value,asDouble(1));
            else if(i.text=="AL.Math.hypot")result=std::hypot(value,asDouble(1));
            else if(i.text=="AL.Math.lerp")result=value+(asDouble(1)-value)*asDouble(2);
            else throw Error("Unknown AL.Math API: "+i.text);
            if(!std::isfinite(result))throw Error("AL.Math result is not finite");stack.emplace_back(result);
          }
          else throw Error("Unknown AL.Math API: "+i.text);
        }
        else if(i.text.rfind("AL.String.",0)==0) {
          auto asString=[&](size_t n)->std::string{if(n>=args.size()||!std::holds_alternative<std::string>(args[n]))throw Error("AL.String expected string argument");return std::get<std::string>(args[n]);};
          const std::string value=asString(0);
          if(i.text=="AL.String.length")stack.emplace_back((int64_t)value.size());
          else if(i.text=="AL.String.upper"||i.text=="AL.String.lower"){
            std::string result=value;
            std::transform(result.begin(),result.end(),result.begin(),[&](unsigned char ch){return (char)(i.text=="AL.String.upper"?std::toupper(ch):std::tolower(ch));});
            stack.emplace_back(std::move(result));
          } else if(i.text=="AL.String.contains")stack.emplace_back(value.find(asString(1))!=std::string::npos);
          else if(i.text=="AL.String.startsWith"){const auto prefix=asString(1);stack.emplace_back(value.rfind(prefix,0)==0);}
          else if(i.text=="AL.String.endsWith"){const auto suffix=asString(1);stack.emplace_back(value.size()>=suffix.size()&&value.compare(value.size()-suffix.size(),suffix.size(),suffix)==0);}
          else if(i.text=="AL.String.replace"){
            const auto search=asString(1),replacement=asString(2);std::string result=value;
            if(!search.empty()){size_t at=0;while((at=result.find(search,at))!=std::string::npos){result.replace(at,search.size(),replacement);at+=replacement.size();}}
            stack.emplace_back(std::move(result));
          } else if(i.text=="AL.String.trim"){
            size_t first=value.find_first_not_of(" \t\n\r\f\v");if(first==std::string::npos)stack.emplace_back(std::string());else{size_t last=value.find_last_not_of(" \t\n\r\f\v");stack.emplace_back(value.substr(first,last-first+1));}
          } else if(i.text=="AL.String.isEmpty")stack.emplace_back(value.empty());
          else if(i.text=="AL.String.indexOf"||i.text=="AL.String.lastIndexOf"){
            std::string needle=asString(1);size_t at=i.text=="AL.String.indexOf"?value.find(needle):value.rfind(needle);stack.emplace_back(at==std::string::npos?(int64_t)-1:(int64_t)at);
          } else if(i.text=="AL.String.repeat"){
            int64_t count=integer(args[1]);if(count<0||count>100000||value.size()*(uint64_t)count>1000000)throw Error("AL.String.repeat result exceeds its safety limit");std::string result;result.reserve(value.size()*(size_t)count);for(int64_t n=0;n<count;++n)result+=value;stack.emplace_back(std::move(result));
          } else throw Error("Unknown AL.String API: "+i.text);
        }
        else if(i.text.rfind("AL.Core.",0)==0) {
          if(i.text=="AL.Core.version")stack.emplace_back(std::string("ALVM 1.0.0"));
          else if(i.text=="AL.Core.toString")stack.emplace_back(show(args[0]));
          else if(i.text=="AL.Core.assert"){if(!boolean(args[0]))throw Error("AL assertion failed: "+std::get<std::string>(args[1]));}
          else throw Error("Unknown AL.Core API: "+i.text);
        }
        else if(i.text.rfind("AL.Collections.",0)==0) {
          auto arrayAt=[&](size_t n)->ArrayPtr{if(n>=args.size())throw Error("AL.Collections missing array argument");auto p=std::get_if<ArrayPtr>(&args[n]);if(!p||!*p)throw Error("AL.Collections expected array");return *p;};
          ArrayPtr array=arrayAt(0);
          if(i.text=="AL.Collections.size")stack.emplace_back((int64_t)array->items.size());
          else if(i.text=="AL.Collections.copy"){auto copy=std::make_shared<Array>();copy->items=array->items;copy->elementKind=array->elementKind;stack.emplace_back(copy);}
          else if(i.text=="AL.Collections.contains"||i.text=="AL.Collections.indexOf"){
            int64_t found=-1;for(size_t n=0;n<array->items.size();++n)if(array->items[n]==args[1]){found=(int64_t)n;break;}
            if(i.text=="AL.Collections.contains")stack.emplace_back(found>=0);else stack.emplace_back(found);
          } else if(i.text=="AL.Collections.append"){
            const Value& value=args[1];if(array->elementKind==std::numeric_limits<size_t>::max())array->elementKind=value.index();if(value.index()!=array->elementKind)throw Error("AL.Collections.append element type mismatch");
            if(array->items.size()>=100000)throw Error("AL.Collections array limit exceeded");array->items.push_back(value);stack.emplace_back(array);
          } else if(i.text=="AL.Collections.removeAt"){
            int64_t index=integer(args[1]);if(index<0||(uint64_t)index>=array->items.size())throw Error("AL.Collections.removeAt index out of bounds");array->items.erase(array->items.begin()+index);stack.emplace_back(array);
          } else if(i.text=="AL.Collections.set"){
            int64_t index=integer(args[1]);if(index<0||(uint64_t)index>=array->items.size())throw Error("AL.Collections.set index out of bounds");if(args[2].index()!=array->elementKind)throw Error("AL.Collections.set element type mismatch");array->items[(size_t)index]=args[2];
          } else if(i.text=="AL.Collections.clear"){array->items.clear();stack.emplace_back(array);}
          else throw Error("Unknown AL.Collections API: "+i.text);
        }
        else if(i.text.rfind("AL.Files.",0)==0) {
          std::string relative=std::get<std::string>(args[0]);
          if(i.text=="AL.Files.exists"){fs::path file=sandboxPath(relative,false);std::error_code ec;stack.emplace_back(fs::is_regular_file(file,ec)&&!ec);}
          else if(i.text=="AL.Files.readText"){fs::path file=sandboxPath(relative,false);std::ifstream input(file,std::ios::binary);if(!input)throw Error("AL.Files.readText cannot open file");std::string value((std::istreambuf_iterator<char>(input)),{});if(value.size()>1000000)throw Error("AL.Files file exceeds 1 MiB");stack.emplace_back(std::move(value));}
          else if(i.text=="AL.Files.writeText"||i.text=="AL.Files.appendText"){
            fs::path file=sandboxPath(relative,true);const std::string& content=std::get<std::string>(args[1]);if(content.size()>1000000)throw Error("AL.Files write exceeds 1 MiB");
            std::ofstream output(file,std::ios::binary|(i.text=="AL.Files.appendText"?std::ios::app:std::ios::trunc));if(!output)throw Error("AL.Files cannot write file");output.write(content.data(),(std::streamsize)content.size());output.flush();if(!output)throw Error("AL.Files write failed");stack.emplace_back(true);
          } else if(i.text=="AL.Files.delete"){fs::path file=sandboxPath(relative,false);std::error_code ec;bool deleted=fs::remove(file,ec);if(ec)throw Error("AL.Files delete failed");stack.emplace_back(deleted);}
          else if(i.text=="AL.Files.size"){fs::path file=sandboxPath(relative,false);std::error_code ec;auto size=fs::file_size(file,ec);if(ec||size>1000000)throw Error("AL.Files.size cannot inspect file");stack.emplace_back((int64_t)size);}
          else throw Error("Unknown AL.Files API: "+i.text);
        }
        else if(i.text.rfind("AL.System.",0)==0) {
          if(i.text=="AL.System.platform")stack.emplace_back(platformName());
          else if(i.text=="AL.System.uptimeMillis")stack.emplace_back(uptimeMillis());
          else if(i.text=="AL.System.randomInt"){int64_t low=integer(args[0]),high=integer(args[1]);if(low>high)throw Error("AL.System.randomInt minimum exceeds maximum");static thread_local std::mt19937_64 random(std::random_device{}());std::uniform_int_distribution<int64_t> distribution(low,high);stack.emplace_back(distribution(random));}
          else throw Error("Unknown AL.System API: "+i.text);
        }
        else if(i.text.rfind("AL.Network.",0)==0) {
          if(i.text=="AL.Network.resolve")stack.emplace_back(resolveNetworkHost(std::get<std::string>(args[0])));
          else if(i.text=="AL.Network.canConnect")stack.emplace_back(networkCanConnect(std::get<std::string>(args[0]),integer(args[1]),integer(args[2])));
          else throw Error("Unknown AL.Network API: "+i.text);
        }
        else if(i.text.rfind("AL.Database.",0)==0) {
          const std::string& name=std::get<std::string>(args[0]);const std::string& key=std::get<std::string>(args[1]);auto values=readDatabase(name);
          if(i.text=="AL.Database.put"){values[key]=std::get<std::string>(args[2]);writeDatabase(name,values);stack.emplace_back(true);}
          else if(i.text=="AL.Database.get"){auto it=values.find(key);stack.emplace_back(it==values.end()?std::get<std::string>(args[2]):it->second);}
          else if(i.text=="AL.Database.contains")stack.emplace_back(values.find(key)!=values.end());
          else if(i.text=="AL.Database.remove"){size_t removed=values.erase(key);if(removed)writeDatabase(name,values);stack.emplace_back(removed!=0);}
          else throw Error("Unknown AL.Database API: "+i.text);
        }
        else if(i.text=="AL.Audio.isSupported")stack.emplace_back(false);
        else {
        auto asString=[&](size_t n)->std::string{if(n>=args.size()||!std::holds_alternative<std::string>(args[n]))throw Error("UI API expected string argument");return std::get<std::string>(args[n]);};
        auto asInt=[&](size_t n)->int64_t{if(n>=args.size())throw Error("UI API missing integer argument");return integer(args[n]);};
        auto asDouble=[&](size_t n)->double{if(n>=args.size()||!std::holds_alternative<double>(args[n]))throw Error("UI API expected double argument");return std::get<double>(args[n]);};
        auto findElement=[&](const std::string& id)->UiElement*{for(auto& e:activeUiElements)if(e.id==id)return &e;return nullptr;};
        if(i.text=="openWindow"){std::string title=asString(0);if(!validWindowName(title))throw Error("invalid window name in .room bytecode");activeUiTitle=std::move(title);activeUiVisible=true;}
        else if(i.text=="screen"||i.text=="game"){activeUiTitle=asString(0);if(i.text=="game"){activeUiElements.clear();activeUiVelocityY.clear();activeUiPhysicsY.clear();}}
        else if(i.text=="text"){std::string id=asString(0),value=asString(1);if(auto* e=findElement(id)){e->kind="text";e->text=value;}else activeUiElements.push_back({"text",id,value,{}});}
        else if(i.text=="textAt"){UiElement label;label.kind="drawText";label.id=asString(0);label.text=asString(1);label.x=asInt(2);label.y=asInt(3);label.w=asInt(4);label.color=asInt(5);if(label.w<6||label.w>96)throw Error("UI.textAt size must be between 6 and 96");if(auto* old=findElement(label.id))*old=label;else activeUiElements.push_back(label);}
        else if(i.text=="sprite"){
          UiElement image;image.kind="sprite";image.id=asString(0);image.text=asString(1);image.x=asInt(2);image.y=asInt(3);image.w=asInt(4);image.h=asInt(5);
          if(!validUiAssetPath(image.text))throw Error("UI.sprite asset path must be a safe relative path such as sprites/player.png");
          if(image.w<=0||image.h<=0||image.w>3200||image.h>3200)throw Error("UI.sprite width and height must be between 1 and 3200");
          if(auto* old=findElement(image.id))*old=image;else activeUiElements.push_back(image);
        }
        else if(i.text=="setVelocityY"){
          std::string id=asString(0);double velocity=asDouble(1);UiElement* element=findElement(id);
          if(!element||(element->kind!="rect"&&element->kind!="circle"&&element->kind!="sprite"))throw Error("UI.setVelocityY requires an existing rect, circle or sprite");
          if(!std::isfinite(velocity)||std::fabs(velocity)>100000.0)throw Error("UI.setVelocityY velocity is outside the supported range");
          activeUiVelocityY[id]=velocity;activeUiPhysicsY[id]=(double)element->y;
        }
        else if(i.text=="physicsStep"){
          std::string id=asString(0);double gravity=asDouble(1),dt=asDouble(2);UiElement* element=findElement(id);
          if(!element||(element->kind!="rect"&&element->kind!="circle"&&element->kind!="sprite"))throw Error("UI.physicsStep requires an existing rect, circle or sprite");
          if(!std::isfinite(gravity)||std::fabs(gravity)>10000.0)throw Error("UI.physicsStep gravity is outside the supported range");
          if(!std::isfinite(dt)||dt<0.0||dt>0.1)throw Error("UI.physicsStep deltaSeconds must be between 0 and 0.1");
          auto position=activeUiPhysicsY.find(id);if(position==activeUiPhysicsY.end())position=activeUiPhysicsY.emplace(id,(double)element->y).first;
          double& velocity=activeUiVelocityY[id];velocity+=gravity*dt;
          if(!std::isfinite(velocity)||std::fabs(velocity)>1000000000.0)throw Error("UI.physicsStep velocity overflow");
          position->second+=velocity*dt;
          const double int64Limit=9223372036854775808.0;
          if(!std::isfinite(position->second)||position->second < -int64Limit || position->second >= int64Limit)throw Error("UI.physicsStep position overflow");
          element->y=(int64_t)std::llround(position->second);
        }
        else if(i.text=="button"){std::string id=asString(0),label=asString(1),callback=asString(2);if(auto* e=findElement(id)){e->kind="button";e->text=label;e->callback=callback;}else activeUiElements.push_back({"button",id,label,callback});}
        else if(i.text=="rect"||i.text=="circle"||i.text=="line"){std::string id=asString(0);UiElement shape;shape.kind=i.text;shape.id=id;if(i.text=="rect"){shape.x=asInt(1);shape.y=asInt(2);shape.w=asInt(3);shape.h=asInt(4);shape.color=asInt(5);if(shape.w<0||shape.h<0)throw Error("UI.rect width and height cannot be negative");}else if(i.text=="circle"){shape.x=asInt(1);shape.y=asInt(2);shape.w=asInt(3);shape.color=asInt(4);if(shape.w<0)throw Error("UI.circle radius cannot be negative");}else{shape.x=asInt(1);shape.y=asInt(2);shape.w=asInt(3);shape.h=asInt(4);shape.color=asInt(5);}if(auto* e=findElement(id))*e=shape;else activeUiElements.push_back(shape);}
        else if(i.text=="remove"){std::string id=asString(0);activeUiElements.erase(std::remove_if(activeUiElements.begin(),activeUiElements.end(),[&](const UiElement& e){return e.id==id;}),activeUiElements.end());activeUiVelocityY.erase(id);activeUiPhysicsY.erase(id);}
        else if(i.text=="setText"){std::string id=asString(0),value=show(args[1]);if(auto* e=findElement(id))e->text=value;else throw Error("UI.setText unknown element: "+id);}
        else if(i.text=="setInt")activeUiInts[asString(0)]=asInt(1);
        else if(i.text=="getInt"){auto it=activeUiInts.find(asString(0));stack.emplace_back(it==activeUiInts.end()?asInt(1):it->second);}
        else if(i.text=="touchArea"){
          UiElement area;area.kind="touchArea";area.id=asString(0);area.x=asInt(1);area.y=asInt(2);area.w=asInt(3);area.h=asInt(4);area.callback=asString(5);
          if(area.w<=0||area.h<=0)throw Error("UI.touchArea width and height must be positive");
          if(auto* old=findElement(area.id))*old=area;else activeUiElements.push_back(area);
        }
        else if(i.text=="frameLoop"){
          activeFrameCallback=asString(0);activeFrameRate=(int)asInt(1);
          if(activeFrameRate<1||activeFrameRate>60)throw Error("UI.frameLoop FPS must be between 1 and 60");
        }
        else if(i.text=="stopLoop"){activeFrameCallback.clear();activeFrameRate=0;}
        else if(i.text=="collides"){
          UiElement* left=findElement(asString(0));UiElement* right=findElement(asString(1));
          stack.emplace_back(left&&right&&uiElementsCollide(*left,*right));
        }
        else if(i.text=="clear"){activeUiElements.clear();activeUiInts.clear();activeUiVelocityY.clear();activeUiPhysicsY.clear();activeFrameCallback.clear();activeFrameRate=0;}
        else throw Error("Unknown UI opcode: "+i.text);
        }
        break;
      }case Op::Neg:{
        Value value=pop();
        if(auto a=std::get_if<int64_t>(&value)){if(*a==std::numeric_limits<int64_t>::min())throw Error("Integer overflow");stack.emplace_back(-*a);}
        else if(auto a=std::get_if<float>(&value))stack.emplace_back(-*a);
        else if(auto a=std::get_if<double>(&value))stack.emplace_back(-*a);
        else throw Error("Unary '-' requires numeric value");
        break;
      }
      case Op::Not:stack.emplace_back(!boolean(pop()));break;
      case Op::Add:{
        Value b=pop(),a=pop();
        if(auto left=std::get_if<std::string>(&a)){auto right=std::get_if<std::string>(&b);if(!right)throw Error("String concatenation requires two strings");stack.emplace_back(*left+*right);}
        else if(auto left=std::get_if<int64_t>(&a)){auto right=std::get_if<int64_t>(&b);if(!right)throw Error("Numeric operand type mismatch");stack.emplace_back(checkedAdd(*left,*right));}
        else if(auto left=std::get_if<float>(&a)){auto right=std::get_if<float>(&b);if(!right)throw Error("Numeric operand type mismatch");stack.emplace_back(*left+*right);}
        else if(auto left=std::get_if<double>(&a)){auto right=std::get_if<double>(&b);if(!right)throw Error("Numeric operand type mismatch");stack.emplace_back(*left+*right);}
        else throw Error("Unsupported operands for +");
        break;
      }
      case Op::Sub:{Value b=pop(),a=pop();if(auto left=std::get_if<int64_t>(&a)){auto right=std::get_if<int64_t>(&b);if(!right)throw Error("Numeric operand type mismatch");stack.emplace_back(checkedSub(*left,*right));}else if(auto left=std::get_if<float>(&a)){auto right=std::get_if<float>(&b);if(!right)throw Error("Numeric operand type mismatch");stack.emplace_back(*left-*right);}else if(auto left=std::get_if<double>(&a)){auto right=std::get_if<double>(&b);if(!right)throw Error("Numeric operand type mismatch");stack.emplace_back(*left-*right);}else throw Error("Unsupported operands for -");break;}
      case Op::Mul:{Value b=pop(),a=pop();if(auto left=std::get_if<int64_t>(&a)){auto right=std::get_if<int64_t>(&b);if(!right)throw Error("Numeric operand type mismatch");stack.emplace_back(checkedMul(*left,*right));}else if(auto left=std::get_if<float>(&a)){auto right=std::get_if<float>(&b);if(!right)throw Error("Numeric operand type mismatch");stack.emplace_back(*left**right);}else if(auto left=std::get_if<double>(&a)){auto right=std::get_if<double>(&b);if(!right)throw Error("Numeric operand type mismatch");stack.emplace_back(*left**right);}else throw Error("Unsupported operands for *");break;}
      case Op::Div:case Op::Mod:{
        Value b=pop(),a=pop();
        if(auto left=std::get_if<int64_t>(&a)){auto right=std::get_if<int64_t>(&b);if(!right)throw Error("Numeric operand type mismatch");if(*right==0)throw Error("Division by zero");if(*left==std::numeric_limits<int64_t>::min()&&*right==-1)throw Error("Integer overflow");stack.emplace_back(i.op==Op::Div?*left / *right:*left % *right);}
        else if(auto left=std::get_if<float>(&a)){auto right=std::get_if<float>(&b);if(!right)throw Error("Numeric operand type mismatch");if(*right==0.0f)throw Error("Division by zero");stack.emplace_back(i.op==Op::Div?*left / *right:std::fmod(*left,*right));}
        else if(auto left=std::get_if<double>(&a)){auto right=std::get_if<double>(&b);if(!right)throw Error("Numeric operand type mismatch");if(*right==0.0)throw Error("Division by zero");stack.emplace_back(i.op==Op::Div?*left / *right:std::fmod(*left,*right));}
        else throw Error("Unsupported operands for / or %");
        break;
      }
      case Op::Eq:case Op::Ne:{Value b=pop(),a=pop();bool same=a.index()==b.index()&&a==b;stack.emplace_back(i.op==Op::Eq?same:!same);break;}
      case Op::Lt:case Op::Gt:case Op::Le:case Op::Ge:{
        Value b=pop(),a=pop();bool result=false;
        if(auto left=std::get_if<int64_t>(&a)){auto right=std::get_if<int64_t>(&b);if(!right)throw Error("Comparison operand type mismatch");result=i.op==Op::Lt?*left<*right:i.op==Op::Gt?*left>*right:i.op==Op::Le?*left<=*right:*left>=*right;}
        else if(auto left=std::get_if<float>(&a)){auto right=std::get_if<float>(&b);if(!right)throw Error("Comparison operand type mismatch");result=i.op==Op::Lt?*left<*right:i.op==Op::Gt?*left>*right:i.op==Op::Le?*left<=*right:*left>=*right;}
        else if(auto left=std::get_if<double>(&a)){auto right=std::get_if<double>(&b);if(!right)throw Error("Comparison operand type mismatch");result=i.op==Op::Lt?*left<*right:i.op==Op::Gt?*left>*right:i.op==Op::Le?*left<=*right:*left>=*right;}
        else throw Error("Comparison requires numeric operands");
        stack.emplace_back(result);break;
      }
      case Op::And:case Op::Or:{bool b=boolean(pop()),a=boolean(pop());stack.emplace_back(i.op==Op::And?(a&&b):(a||b));break;}
      case Op::NewArray:{if(i.arg<0||(uint64_t)i.arg>stack.size())throw Error("Invalid array construction");auto a=std::make_shared<Array>();a->items.resize((size_t)i.arg);for(size_t k=(size_t)i.arg;k>0;--k)a->items[k-1]=pop();if(!a->items.empty()){a->elementKind=a->items[0].index();for(const auto& v:a->items)if(v.index()!=a->elementKind)throw Error("Array element type mismatch in bytecode");}stack.emplace_back(a);break;}
      case Op::NewArraySized:{int64_t length=integer(pop());if(length<0||length>100000)throw Error("Array length must be between 0 and 100000");auto a=std::make_shared<Array>();a->items.resize((size_t)length);if(i.arg==(int64_t)Type::Int){a->elementKind=0;for(auto& value:a->items)value=(int64_t)0;}else if(i.arg==(int64_t)Type::String){a->elementKind=1;for(auto& value:a->items)value=std::string();}else if(i.arg==(int64_t)Type::Bool){a->elementKind=2;for(auto& value:a->items)value=false;}else if(i.arg==(int64_t)Type::Float){a->elementKind=5;for(auto& value:a->items)value=0.0f;}else if(i.arg==(int64_t)Type::Double){a->elementKind=6;for(auto& value:a->items)value=0.0;}else throw Error("Invalid sized-array element type");stack.emplace_back(a);break;}
      case Op::ArrayGet:{auto index=integer(pop());Value base=pop();auto a=std::get_if<ArrayPtr>(&base);if(!a||!*a)throw Error("Array access on non-array value");if(index<0||(uint64_t)index>=(*a)->items.size())throw Error("Array index out of bounds");stack.push_back((*a)->items[(size_t)index]);break;}
      case Op::ArraySet:{Value value=pop();auto index=integer(pop());Value base=pop();auto a=std::get_if<ArrayPtr>(&base);if(!a||!*a)throw Error("Array assignment on non-array value");if(index<0||(uint64_t)index>=(*a)->items.size())throw Error("Array index out of bounds");if((*a)->elementKind==std::numeric_limits<size_t>::max())(*a)->elementKind=value.index();if(value.index()!=(*a)->elementKind)throw Error("Array element type mismatch");(*a)->items[(size_t)index]=std::move(value);break;}
      case Op::ArrayLength:{Value base=pop();auto a=std::get_if<ArrayPtr>(&base);if(!a||!*a)throw Error(".length on non-array value");stack.emplace_back((int64_t)(*a)->items.size());break;}
      case Op::NewObject:{if(i.arg<0||(uint64_t)i.arg>=classes.size())throw Error("Invalid class allocation");auto obj=std::make_shared<Object>();obj->classId=(size_t)i.arg;for(Type type:classes[obj->classId].fieldTypes){if(type==Type::Int)obj->fields.emplace_back((int64_t)0);else if(type==Type::String)obj->fields.emplace_back(std::string());else if(type==Type::Bool)obj->fields.emplace_back(false);else if(type==Type::Float)obj->fields.emplace_back(0.0f);else if(type==Type::Double)obj->fields.emplace_back(0.0);else throw Error("Unsupported object field type");}stack.emplace_back(obj);break;}
      case Op::GetField:{Value base=pop();auto obj=std::get_if<ObjectPtr>(&base);if(!obj||!*obj)throw Error("Field read on non-object value");if(i.arg<0||(uint64_t)i.arg>=(*obj)->fields.size())throw Error("Object field index out of bounds");stack.push_back((*obj)->fields[(size_t)i.arg]);break;}
      case Op::SetField:{Value value=pop(),base=pop();auto obj=std::get_if<ObjectPtr>(&base);if(!obj||!*obj)throw Error("Field write on non-object value");if(i.arg<0||(uint64_t)i.arg>=(*obj)->fields.size())throw Error("Object field index out of bounds");Type expected=classes[(*obj)->classId].fieldTypes[(size_t)i.arg];size_t actual=value.index();size_t expectedIndex=expected==Type::Int?0:expected==Type::String?1:expected==Type::Bool?2:expected==Type::Float?5:6;if(actual!=expectedIndex)throw Error("Object field type mismatch");(*obj)->fields[(size_t)i.arg]=std::move(value);break;}
      case Op::Call:{
        size_t target=(size_t)i.arg;const auto& callee=functions[target];if(frames.size()>=kMaxCallDepth)throw Error("Maximum call depth exceeded");
        if(callee.localCount>kMaxActiveFrameLocalSlots-activeLocalSlots)throw Error("Maximum active frame local-slot budget exceeded");
        size_t count=(size_t)callee.parameterCount+(callee.ownerClassId>=0?1:0);std::vector<Value> args(count);for(size_t k=count;k>0;--k)args[k-1]=pop();
        if(callee.ownerClassId>=0){auto obj=std::get_if<ObjectPtr>(&args[0]);if(!obj||!*obj||!isInstanceOf((*obj)->classId,(size_t)callee.ownerClassId,classes))throw Error("Instance method called with incompatible receiver object");}
        Frame next;next.function=target;next.locals.resize(callee.localCount);next.stackBase=stack.size();for(size_t k=0;k<args.size();++k)next.locals[k]=std::move(args[k]);activeLocalSlots+=callee.localCount;frames.push_back(std::move(next));break;
      }
      case Op::Ret:{bool returns=fn.returnType!=Type::Void;Value result;if(returns)result=pop();size_t base=frame.stackBase;size_t frameLocalSlots=frame.locals.size();if(frameLocalSlots>activeLocalSlots)throw Error("Call frame local-slot accounting underflow");frames.pop_back();activeLocalSlots-=frameLocalSlots;if(frames.empty())return;if(stack.size()<base)throw Error("Call frame stack underflow");stack.resize(base);if(returns)stack.push_back(std::move(result));break;}
      case Op::Jump:frame.pc=(size_t)i.arg;break;
      case Op::JumpFalse:{bool cond=boolean(pop());if(!cond)frame.pc=(size_t)i.arg;break;}
      case Op::Halt:return;
    }
  }
}
} // namespace al

int main(int argc,char** argv){try{if(argc<3){std::cerr<<"Usage: alvm compile <file.al> [-o file.room] | link <entry.al> <module.al>... -o file.room | run <file.room> | disasm <file.room>\n";return 2;}std::string command=argv[1],input=argv[2];if(command=="link"){std::string output;std::vector<std::string> files;for(int index=2;index<argc;++index){std::string argument=argv[index];if(argument=="-o"){if(index+1>=argc)throw al::Error("link requires an output path after -o");output=argv[++index];}else files.push_back(argument);}if(files.size()<2)throw al::Error("alvm link requires an entry .al file and at least one module .al file");if(output.empty())throw al::Error("alvm link requires -o <output.room>");auto extractBody=[&](const std::string& raw,const std::string& filename)->std::string{
std::vector<std::string> lines;std::istringstream input(raw);std::string line;while(std::getline(input,line))lines.push_back(line);
auto trim=[](std::string value){size_t first=value.find_first_not_of(" \t\r");if(first==std::string::npos)return std::string();size_t last=value.find_last_not_of(" \t\r");return value.substr(first,last-first+1);};
size_t first=0;while(first<lines.size()&&trim(lines[first]).empty())++first;
if(first==lines.size())throw al::Error("AL module is empty: "+filename);
std::string header=trim(lines[first]);
if(!(header.rfind("room ",0)==0||header.rfind("Room ",0)==0||header.rfind("class ",0)==0)||header.find('{')==std::string::npos)throw al::Error("AL module must begin with a room/class declaration: "+filename);
size_t last=lines.size();while(last>first+1&&trim(lines[last-1]).empty())--last;
if(last<=first+1||trim(lines[last-1])!="}")throw al::Error("AL module must end with its outer closing brace on a separate line: "+filename);
std::string body;
size_t brace=lines[first].find('{');
body+=lines[first].substr(brace+1);body+='\n';
for(size_t n=first+1;n<last-1;++n){body+=lines[n];body+='\n';}
return body;
};
std::string source="room LinkedProgram {\n";
for(const auto& file:files){std::ifstream stream(file,std::ios::binary);if(!stream)throw al::Error("Cannot open AL module: "+file);std::string raw((std::istreambuf_iterator<char>(stream)),{});source+="/* AL source unit: "+file+" */\n";source+=extractBody(raw,file);source+="\n";}
source+="}\n";
al::Program program=al::Parser(source).parse();al::SemanticAnalyzer().analyze(program);auto ir=al::IRGenerator().generate(program);auto bc=al::BytecodeLowerer().lower(ir);al::saveRoom(output,bc);std::cout<<"Linked "<<files.size()<<" AL source units into "<<output<<" ("<<bc.functions.size()<<" functions, "<<bc.classes.size()<<" classes)\n";}else if(command=="compile"){std::ifstream f(input);if(!f)throw al::Error("Cannot open source file");std::string source((std::istreambuf_iterator<char>(f)),{});al::Program program=al::Parser(source).parse();al::SemanticAnalyzer().analyze(program);auto ir=al::IRGenerator().generate(program);auto bc=al::BytecodeLowerer().lower(ir);std::string output=input;auto dot=output.find_last_of('.');if(dot!=std::string::npos)output.resize(dot);output+=".room";for(int i=3;i+1<argc;++i)if(std::string(argv[i])=="-o")output=argv[i+1];al::saveRoom(output,bc);std::cout<<"Compiled "<<output<<" ("<<bc.functions.size()<<" functions, "<<bc.classes.size()<<" classes)\n";}else if(command=="run"){al::execute(al::loadRoom(input));}else if(command=="ui"){auto program=al::loadRoom(input);al::execute(program);std::cout<<al::uiJson()<<'\n';}else if(command=="ui-event"){if(argc<5||((argc-3)%2)!=0)throw al::Error("Usage: alvm ui-event <file.room> <handler> <button-id> [<handler> <button-id> ...]");auto program=al::loadRoom(input);al::execute(program);for(int event=3;event+1<argc;event+=2)al::execute(program,argv[event],argv[event+1]);std::cout<<al::uiJson()<<'\n';}else if(command=="disasm"){auto bc=al::loadRoom(input);al::verify(bc);for(const auto& cls:bc.classes)std::cout<<"class "<<cls.name<<" fields="<<cls.fieldTypes.size()<<'\n';for(const auto& fn:bc.functions){std::cout<<"function "<<fn.name<<" locals="<<fn.localCount<<" params="<<fn.parameterCount<<'\n';for(size_t i=0;i<fn.code.size();++i)std::cout<<i<<": op="<<(int)fn.code[i].op<<" arg="<<fn.code[i].arg<<(fn.code[i].text.empty()?"":" text=\""+fn.code[i].text+"\"")<<'\n';}}else throw al::Error("Unknown command: "+command);return 0;}catch(const std::exception& e){std::cerr<<"AL error: "<<e.what()<<'\n';return 1;}}
